-- Explicit owner migration. No startup DDL, credentials or role provisioning.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,10);
ALTER TABLE carbon.calculation_snapshots ADD COLUMN IF NOT EXISTS namespace text NOT NULL DEFAULT 'base' CHECK(namespace IN('base','whole_life_inputs_0_3'));
ALTER TABLE carbon.calculation_job_reviews ADD COLUMN IF NOT EXISTS subject_namespace text NOT NULL DEFAULT 'base' CHECK(subject_namespace IN('base','whole_life'));
ALTER TABLE carbon.calculation_job_reviews ADD COLUMN IF NOT EXISTS review_namespace text NOT NULL DEFAULT 'base' CHECK(review_namespace IN('base','whole_life'));
ALTER TABLE carbon.calculation_job_reviews ADD COLUMN IF NOT EXISTS review_kind text NOT NULL DEFAULT 'ReviewDecision' CHECK(length(review_kind) BETWEEN 1 AND 100);
ALTER TABLE carbon.calculation_job_reviews DROP CONSTRAINT IF EXISTS calculation_job_reviews_pkey;
ALTER TABLE carbon.calculation_job_reviews ADD PRIMARY KEY(workspace_id,project_id,job_id,subject_namespace,subject_kind,subject_id);
CREATE TABLE IF NOT EXISTS carbon.whole_life_record_sources (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,record_kind text NOT NULL,record_id uuid NOT NULL,
 record_hash text NOT NULL CHECK(record_hash ~ '^[0-9a-f]{64}$'),
 namespace text GENERATED ALWAYS AS ('whole_life'::text) STORED,
 artifact_id uuid NOT NULL,sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length>=0),
 PRIMARY KEY(workspace_id,project_id,record_kind,record_id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,namespace,record_kind,record_id,record_hash) REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_policies (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,
 namespace text GENERATED ALWAYS AS ('whole_life'::text) STORED,
 kind text GENERATED ALWAYS AS ('ExtensionPolicy'::text) STORED,
 content_hash text NOT NULL CHECK(content_hash ~ '^[0-9a-f]{64}$'),
 created_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,namespace,kind,id,content_hash) REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
CREATE OR REPLACE FUNCTION carbon.whole_life_access(ws uuid,project uuid,iss text,sub text,root_kind text,root_id uuid,root_hash text DEFAULT NULL)
RETURNS boolean LANGUAGE sql STABLE AS $$
 WITH RECURSIVE selected(namespace,kind,id,hash) AS(
  SELECT namespace,kind,id,content_hash FROM carbon.records WHERE workspace_id=ws AND project_id=project AND namespace='whole_life' AND kind=root_kind AND id=root_id AND(root_hash IS NULL OR content_hash=root_hash)
  UNION SELECT e.target_namespace,e.target_kind,e.target_id,e.target_hash FROM carbon.record_edges e JOIN selected x ON(x.namespace,x.kind,x.id,x.hash)=(e.source_namespace,e.source_kind,e.source_id,e.source_hash) WHERE e.workspace_id=ws AND e.project_id=project
 ), sources(id,hash,length) AS(
  SELECT p.artifact_id,p.sha256,p.byte_length FROM selected x JOIN carbon.whole_life_record_sources p ON(p.workspace_id,p.project_id,p.namespace,p.record_kind,p.record_id,p.record_hash)=(ws,project,x.namespace,x.kind,x.id,x.hash)
  UNION SELECT (r.projection->>'source_document_id')::uuid,r.projection->>'source_content_hash',NULL::bigint FROM selected x JOIN carbon.records r ON(r.workspace_id,r.project_id,r.namespace,r.kind,r.id,r.content_hash)=(ws,project,x.namespace,x.kind,x.id,x.hash) WHERE r.namespace='base' AND r.kind='Evidence'
 ) SELECT EXISTS(SELECT 1 FROM selected) AND NOT EXISTS(SELECT 1 FROM sources x LEFT JOIN carbon.artifacts a ON(a.workspace_id,a.project_id,a.id,a.sha256)=(ws,project,x.id,x.hash) WHERE a.id IS NULL OR(x.length IS NOT NULL AND a.byte_length<>x.length) OR NOT(a.visibility='workspace_members' OR EXISTS(SELECT 1 FROM carbon.artifact_grants g WHERE(g.workspace_id,g.project_id,g.artifact_id)=(ws,project,a.id) AND g.actor_iss=iss AND g.actor_sub=sub AND g.active)));
$$;
CREATE TABLE IF NOT EXISTS carbon.whole_life_previews (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,
 preview_hash text NOT NULL CHECK(preview_hash ~ '^[0-9a-f]{64}$'),
 scenario_id uuid NOT NULL,scenario_revision_id uuid NOT NULL,
 parent_revision_id uuid,parent_revision_hash text CHECK(parent_revision_hash ~ '^[0-9a-f]{64}$'),
 expires_at timestamptz NOT NULL,created_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,id),
 CHECK((parent_revision_id IS NULL)=(parent_revision_hash IS NULL)),
 FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_inputs (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,id uuid NOT NULL,
 scenario_id uuid NOT NULL,scenario_revision_id uuid NOT NULL,scenario_hash text NOT NULL CHECK(scenario_hash ~ '^[0-9a-f]{64}$'),
 input_hash text NOT NULL CHECK(input_hash ~ '^[0-9a-f]{64}$'),
 sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length>0 AND byte_length<=268435456),
 base_snapshot_id uuid NOT NULL,base_result_hash text NOT NULL CHECK(base_result_hash ~ '^[0-9a-f]{64}$'),
 purpose text NOT NULL CHECK(purpose IN('draft_validation','calculation_input')),created_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,base_snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_input_sources (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,input_id uuid NOT NULL,
 artifact_id uuid NOT NULL,sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),byte_length bigint NOT NULL CHECK(byte_length>=0),
 PRIMARY KEY(workspace_id,project_id,input_id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,input_id) REFERENCES carbon.whole_life_inputs(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.whole_life_input_reviews (
 workspace_id uuid NOT NULL,project_id uuid NOT NULL,input_id uuid NOT NULL,
 subject_namespace text NOT NULL CHECK(subject_namespace IN('base','whole_life')),subject_kind text NOT NULL,subject_id uuid NOT NULL,
 review_namespace text NOT NULL CHECK(review_namespace IN('base','whole_life')),review_kind text NOT NULL,
 review_id uuid NOT NULL,review_hash text NOT NULL CHECK(review_hash ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,input_id,subject_namespace,subject_kind,subject_id),
 FOREIGN KEY(workspace_id,project_id,input_id) REFERENCES carbon.whole_life_inputs(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,review_namespace,review_kind,review_id,review_hash) REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['whole_life_policies','whole_life_record_sources','whole_life_previews','whole_life_inputs','whole_life_input_sources','whole_life_input_reviews'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(10) ON CONFLICT DO NOTHING;
COMMIT;
