-- Bounded disposable metadata cache, not credentials and not a domain writer.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,8);
CREATE TABLE IF NOT EXISTS carbon.history_snapshots (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL,
 actor_iss text NOT NULL, actor_sub text NOT NULL,
 kind text NOT NULL CHECK(kind IN('jobs','imports','calculations','reports')),
 filter_hash text NOT NULL CHECK(filter_hash ~ '^[0-9a-f]{64}$'),
 view_hash text NOT NULL CHECK(view_hash ~ '^[0-9a-f]{64}$'),
 created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
 expires_at timestamptz NOT NULL DEFAULT(clock_timestamp()+interval '5 minutes'),
 item_count integer NOT NULL CHECK(item_count BETWEEN 0 AND 10000),
 byte_count integer NOT NULL CHECK(byte_count BETWEEN 0 AND 8388608),
 PRIMARY KEY(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id),
 FOREIGN KEY(workspace_id,actor_iss,actor_sub) REFERENCES carbon.memberships(workspace_id,actor_iss,actor_sub)
);
CREATE INDEX IF NOT EXISTS history_snapshot_reuse ON carbon.history_snapshots(workspace_id,project_id,actor_iss,actor_sub,kind,filter_hash,view_hash,expires_at);
CREATE INDEX IF NOT EXISTS history_snapshot_expiry ON carbon.history_snapshots(workspace_id,actor_iss,actor_sub,created_at);
CREATE TABLE IF NOT EXISTS carbon.history_snapshot_items (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, snapshot_id uuid NOT NULL,
 -- One overflow sentinel is permitted only inside the creating transaction;
 -- application rejects/rolls it back before publishing a >10000 item view.
 ordinal integer NOT NULL CHECK(ordinal BETWEEN 0 AND 10000),
 item_id uuid NOT NULL, namespace text NOT NULL CHECK(namespace IN('base','whole_life_inputs_0_3')),
 access_kind text NOT NULL CHECK(access_kind IN('calculation','base_import','quantity','mapping','report','report_job','whole_life')),
 access_id uuid NOT NULL,
 raw bytea NOT NULL CHECK(octet_length(raw)>0 AND octet_length(raw)<=4096),
 PRIMARY KEY(workspace_id,project_id,snapshot_id,ordinal),
 FOREIGN KEY(workspace_id,project_id,snapshot_id) REFERENCES carbon.history_snapshots(workspace_id,project_id,id) ON DELETE CASCADE
);
-- Metadata-only exact-source authorization. The HTTP service separately
-- rechecks current application membership before reaching this helper.
CREATE OR REPLACE FUNCTION carbon.history_access(ws uuid, project uuid, iss text, sub text, source_kind text, source_id uuid)
RETURNS boolean LANGUAGE plpgsql STABLE AS $$
DECLARE answer boolean; root_ns text; root_kind text; root_id uuid;
BEGIN
 IF source_kind='calculation' THEN
  SELECT EXISTS(SELECT 1 FROM carbon.calculation_job_inputs WHERE workspace_id=ws AND project_id=project AND job_id=source_id)
   AND NOT EXISTS(SELECT 1 FROM carbon.calculation_job_sources x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id)=(x.workspace_id,x.project_id,x.artifact_id)
    WHERE x.workspace_id=ws AND x.project_id=project AND x.job_id=source_id AND (a.id IS NULL OR a.sha256<>x.sha256 OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active)))) INTO answer;
  RETURN coalesce(answer,false);
 ELSIF source_kind='base_import' THEN
  SELECT EXISTS(SELECT 1 FROM carbon.base_import_sources WHERE workspace_id=ws AND project_id=project AND import_id=source_id)
   AND NOT EXISTS(SELECT 1 FROM carbon.base_import_sources x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id)=(x.workspace_id,x.project_id,x.artifact_id)
    WHERE x.workspace_id=ws AND x.project_id=project AND x.import_id=source_id AND(a.id IS NULL OR a.sha256<>x.sha256 OR a.byte_length<>x.byte_length OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active)))) INTO answer;
  RETURN coalesce(answer,false);
 ELSIF source_kind='report' THEN
  SELECT carbon.history_access(ws,project,iss,sub,'calculation',c.job_id) INTO answer FROM carbon.report_states r JOIN carbon.calculation_snapshots c ON(c.workspace_id,c.project_id,c.snapshot_id,c.result_hash)=(r.workspace_id,r.project_id,r.snapshot_id,r.result_hash) WHERE r.workspace_id=ws AND r.project_id=project AND r.id=source_id;
  RETURN coalesce(answer,false);
 ELSIF source_kind='report_job' THEN
  SELECT carbon.history_access(ws,project,iss,sub,'calculation',c.job_id) INTO answer FROM carbon.report_job_inputs r JOIN carbon.calculation_snapshots c ON(c.workspace_id,c.project_id,c.snapshot_id,c.result_hash)=(r.workspace_id,r.project_id,r.snapshot_id,r.result_hash) WHERE r.workspace_id=ws AND r.project_id=project AND r.job_id=source_id;
  RETURN coalesce(answer,false);
 ELSIF source_kind='mapping' THEN
  root_ns:='base';root_kind:='MappingJobInput';root_id:=source_id;
 ELSIF source_kind='quantity' THEN
  -- A queued QI source pin must be authoritative; SHA-only artifact guessing
  -- is insufficient when another artifact contains identical bytes.
  SELECT a.parent_namespace,a.parent_kind,a.parent_id INTO root_ns,root_kind,root_id
   FROM carbon.records i JOIN carbon.job_artifacts f ON(f.workspace_id,f.project_id,f.job_id)=(i.workspace_id,i.project_id,(i.projection->>'job_id')::uuid) AND f.role='source'
   JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=(i.workspace_id,i.project_id,(i.projection->>'source_artifact_id')::uuid,i.projection->>'source_hash',f.byte_length) AND a.sha256=f.sha256
   WHERE i.workspace_id=ws AND i.project_id=project AND i.namespace='quantity' AND i.kind='ImportIntent' AND i.projection->>'job_id'=source_id::text
   AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active));
  IF root_id IS NULL AND NOT EXISTS(SELECT 1 FROM carbon.records i WHERE i.workspace_id=ws AND i.project_id=project AND i.namespace='quantity' AND i.kind='ImportIntent' AND i.projection->>'job_id'=source_id::text AND i.projection->>'source_artifact_id' IS NOT NULL AND i.projection->>'source_hash' IS NOT NULL) THEN
   -- Only a pre-existing prepared job may use its own exact typed legacy pin.
   -- Never substitute an arbitrary artifact with matching bytes.
   SELECT a.parent_namespace,a.parent_kind,a.parent_id INTO root_ns,root_kind,root_id
    FROM carbon.quantity_prepares p JOIN carbon.job_artifacts f ON(f.workspace_id,f.project_id,f.job_id)=(p.workspace_id,p.project_id,p.job_id) AND f.role='source' AND(f.sha256,f.byte_length)=(p.source_hash,p.source_length)
    JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=(p.workspace_id,p.project_id,p.source_artifact_id,p.source_hash,p.source_length)
    WHERE p.workspace_id=ws AND p.project_id=project AND p.job_id=source_id
    AND(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active));
  END IF;
 ELSE RETURN false;
 END IF;
 IF root_id IS NULL THEN RETURN false; END IF;
 WITH RECURSIVE selected(namespace,kind,id,hash) AS(
  SELECT namespace,kind,id,content_hash FROM carbon.records WHERE workspace_id=ws AND project_id=project AND namespace=root_ns AND kind=root_kind AND id=root_id
  UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN selected s ON(s.namespace,s.kind,s.id,s.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=ws AND e.project_id=project
 ), sources(id,hash) AS(
  SELECT (r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash' FROM selected s JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(ws,project,s.namespace,s.kind,s.id,s.hash) WHERE r.namespace='base' AND r.kind='Evidence'
  UNION SELECT x.artifact_id,x.sha256 FROM selected s JOIN carbon.base_import_prepares p ON(p.workspace_id,p.project_id,p.dataset_revision_id,p.dataset_hash)=(ws,project,s.id,s.hash) JOIN carbon.base_import_sources x USING(workspace_id,project_id,import_id) WHERE s.namespace='base' AND s.kind='DatasetManifest'
  UNION SELECT x.artifact_id,x.sha256 FROM selected s JOIN carbon.base_import_receipts p ON(p.workspace_id,p.project_id,p.dataset_revision_id,p.dataset_hash)=(ws,project,s.id,s.hash) JOIN carbon.base_import_sources x USING(workspace_id,project_id,import_id) WHERE s.namespace='base' AND s.kind='DatasetManifest'
  UNION SELECT p.source_artifact_id,p.source_hash FROM selected s JOIN carbon.quantity_prepares p ON(p.workspace_id,p.project_id,p.dataset_revision_id,p.dataset_hash)=(ws,project,s.id,s.hash) WHERE s.namespace='base' AND s.kind='DatasetManifest'
 ) SELECT EXISTS(SELECT 1 FROM selected) AND NOT EXISTS(SELECT 1 FROM sources x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=(ws,project,x.id,x.hash) WHERE a.id IS NULL OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active))) INTO answer;
 RETURN coalesce(answer,false);
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(8) ON CONFLICT DO NOTHING;
COMMIT;
