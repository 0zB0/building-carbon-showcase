-- Explicit owner migration after 0010; no startup DDL or credential lifecycle.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,11);
CREATE TABLE IF NOT EXISTS carbon.whole_life_imports (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,job_id uuid NOT NULL,
 resource_type text NOT NULL CHECK(resource_type IN('project_context','operational_models','systems_equipment','operational_inputs','lifecycle_inputs','transport_inputs','mapping_rules')),
 artifact_id uuid NOT NULL,source_sha256 text NOT NULL CHECK(source_sha256 ~ '^[0-9a-f]{64}$'),
 source_length bigint NOT NULL CHECK(source_length BETWEEN 1 AND 8388608),
 base_snapshot_id uuid NOT NULL,
 options bytea NOT NULL CHECK(octet_length(options) BETWEEN 1 AND 65536),
 created_at timestamptz NOT NULL,expires_at timestamptz NOT NULL,actor_iss text NOT NULL,actor_sub text NOT NULL,
 PRIMARY KEY(workspace_id,project_id,id),UNIQUE(workspace_id,job_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,base_snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id),
 CHECK(expires_at>created_at)
);
CREATE INDEX IF NOT EXISTS whole_life_imports_history ON carbon.whole_life_imports(workspace_id,project_id,created_at,id);
CREATE TABLE IF NOT EXISTS carbon.whole_life_import_sources (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,artifact_id uuid NOT NULL,
 sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length>=0),
 PRIMARY KEY(workspace_id,project_id,id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,id) REFERENCES carbon.whole_life_imports(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_import_prepares (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,
 preview_hash text NOT NULL CHECK(preview_hash ~ '^[0-9a-f]{64}$'),candidate_hash text NOT NULL CHECK(candidate_hash ~ '^[0-9a-f]{64}$'),
 sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length BETWEEN 1 AND 12582912),
 issue_count integer NOT NULL CHECK(issue_count>=0),
 PRIMARY KEY(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,id) REFERENCES carbon.whole_life_imports(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_import_commits (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,
 resource_id uuid NOT NULL,resource_hash text NOT NULL CHECK(resource_hash ~ '^[0-9a-f]{64}$'),
 namespace text GENERATED ALWAYS AS('whole_life'::text) STORED,
 kind text GENERATED ALWAYS AS('ExtensionResourceRevision'::text) STORED,
 committed_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,id) REFERENCES carbon.whole_life_import_prepares(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,namespace,kind,resource_id,resource_hash) REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_comparisons (
 workspace_id uuid NOT NULL,id uuid NOT NULL,
 baseline_project_id uuid NOT NULL,baseline_snapshot_id uuid NOT NULL,baseline_result_hash text NOT NULL CHECK(baseline_result_hash ~ '^[0-9a-f]{64}$'),
 alternative_project_id uuid NOT NULL,alternative_snapshot_id uuid NOT NULL,alternative_result_hash text NOT NULL CHECK(alternative_result_hash ~ '^[0-9a-f]{64}$'),
 content_hash text NOT NULL CHECK(content_hash ~ '^[0-9a-f]{64}$'),sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length BETWEEN 1 AND 33554432),
 created_at timestamptz NOT NULL,actor_iss text NOT NULL,actor_sub text NOT NULL,
 PRIMARY KEY(workspace_id,id),
 FOREIGN KEY(workspace_id,baseline_project_id,baseline_snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id),
 FOREIGN KEY(workspace_id,alternative_project_id,alternative_snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['whole_life_imports','whole_life_import_sources','whole_life_import_prepares','whole_life_import_commits','whole_life_comparisons'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
ALTER TABLE carbon.history_snapshot_items DROP CONSTRAINT IF EXISTS history_snapshot_items_access_kind_check;
ALTER TABLE carbon.history_snapshot_items ADD CHECK(access_kind IN('calculation','base_import','quantity','mapping','report','report_job','whole_life','whole_life_import'));
DO $$ BEGIN
 IF to_regprocedure('carbon.history_access_v1(uuid,uuid,text,text,text,uuid)') IS NULL THEN
  ALTER FUNCTION carbon.history_access(uuid,uuid,text,text,text,uuid) RENAME TO history_access_v1;
 END IF;
END $$;
CREATE OR REPLACE FUNCTION carbon.whole_life_import_access(ws uuid,project uuid,iss text,sub text,import_id uuid)
RETURNS boolean LANGUAGE sql STABLE AS $$
 WITH intent AS(SELECT i.*,c.job_id AS base_job FROM carbon.whole_life_imports i JOIN carbon.calculation_snapshots c ON(c.workspace_id,c.project_id,c.snapshot_id)=(i.workspace_id,i.project_id,i.base_snapshot_id) WHERE i.workspace_id=ws AND i.project_id=project AND i.id=import_id),required(artifact_id,sha256,byte_length) AS(SELECT artifact_id,source_sha256,source_length FROM intent UNION SELECT x.artifact_id,x.sha256,x.byte_length FROM carbon.whole_life_import_sources x WHERE x.workspace_id=ws AND x.project_id=project AND x.id=import_id)
 SELECT EXISTS(SELECT 1 FROM intent WHERE carbon.history_access_v1(ws,project,iss,sub,'calculation',base_job)) AND NOT EXISTS(SELECT 1 FROM required x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256,a.byte_length)=(ws,project,x.artifact_id,x.sha256,x.byte_length) WHERE a.id IS NULL OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active)));
$$;
CREATE OR REPLACE FUNCTION carbon.history_access(ws uuid,project uuid,iss text,sub text,source_kind text,source_id uuid)
RETURNS boolean LANGUAGE sql STABLE AS $$
 SELECT CASE WHEN source_kind='whole_life_import' THEN carbon.whole_life_import_access(ws,project,iss,sub,source_id) ELSE carbon.history_access_v1(ws,project,iss,sub,source_kind,source_id) END;
$$;
INSERT INTO carbon.schema_migrations(version) VALUES(11) ON CONFLICT DO NOTHING;
COMMIT;
