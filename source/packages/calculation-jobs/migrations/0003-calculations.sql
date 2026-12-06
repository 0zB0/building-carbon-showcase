-- Explicit owner operation after migrations 0001 and 0002. No startup DDL.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,3);
CREATE TABLE IF NOT EXISTS carbon.calculation_job_inputs (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 input_sha256 text NOT NULL CHECK(input_sha256 ~ '^[0-9a-f]{64}$'),
 input_length bigint NOT NULL CHECK(input_length>0 AND input_length<=268435456),
 input_hash text NOT NULL CHECK(input_hash ~ '^[0-9a-f]{64}$'),
 scenario_id uuid NOT NULL, scenario_revision_id uuid NOT NULL,
 scenario_hash text NOT NULL CHECK(scenario_hash ~ '^[0-9a-f]{64}$'),
 snapshot_id uuid NOT NULL, assessment_id uuid NOT NULL, assessment_revision_id uuid NOT NULL,
 PRIMARY KEY(workspace_id,project_id,job_id), UNIQUE(workspace_id,project_id,snapshot_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.calculation_job_sources (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 artifact_id uuid NOT NULL, sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,job_id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.calculation_job_inputs(workspace_id,project_id,job_id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.calculation_job_reviews (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 subject_kind text NOT NULL, subject_id uuid NOT NULL, review_id uuid NOT NULL,
 review_hash text NOT NULL CHECK(review_hash ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,job_id,subject_kind,subject_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.calculation_job_inputs(workspace_id,project_id,job_id)
);
-- Prepared ledger rows are inaccessible until calculation_snapshots publication.
CREATE TABLE IF NOT EXISTS carbon.calculation_lines (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 snapshot_id uuid NOT NULL, ordinal integer NOT NULL CHECK(ordinal>=0 AND ordinal<10000),
 stable_line_key text NOT NULL CHECK(stable_line_key ~ '^[0-9a-f]{64}$'),
 report_set_id text NOT NULL CHECK(length(report_set_id) BETWEEN 1 AND 200),
 scope_id uuid NOT NULL, module_id text NOT NULL CHECK(length(module_id) BETWEEN 1 AND 200),
 raw bytea NOT NULL CHECK(octet_length(raw)<=131072), raw_sha256 text NOT NULL CHECK(raw_sha256 ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,snapshot_id,ordinal),
 UNIQUE(workspace_id,project_id,snapshot_id,stable_line_key),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.calculation_job_inputs(workspace_id,project_id,job_id)
);
CREATE INDEX IF NOT EXISTS calculation_lines_filters ON carbon.calculation_lines(workspace_id,project_id,snapshot_id,report_set_id,scope_id,module_id,ordinal);
CREATE TABLE IF NOT EXISTS carbon.calculation_coverage_items (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 snapshot_id uuid NOT NULL, kind text NOT NULL CHECK(kind IN('cells','excluded_scope_ids','limitations')),
 ordinal integer NOT NULL CHECK(ordinal>=0 AND ordinal<1000000),
 raw bytea NOT NULL CHECK(octet_length(raw)<=4194304),
 raw_sha256 text NOT NULL CHECK(raw_sha256 ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,snapshot_id,kind,ordinal),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.calculation_job_inputs(workspace_id,project_id,job_id)
);
CREATE TABLE IF NOT EXISTS carbon.calculation_snapshots (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, snapshot_id uuid NOT NULL, job_id uuid NOT NULL,
 scenario_id uuid NOT NULL, scenario_revision_id uuid NOT NULL, scenario_hash text NOT NULL,
 input_hash text NOT NULL CHECK(input_hash ~ '^[0-9a-f]{64}$'), result_hash text NOT NULL CHECK(result_hash ~ '^[0-9a-f]{64}$'),
 artifact_sha256 text NOT NULL CHECK(artifact_sha256 ~ '^[0-9a-f]{64}$'),
 artifact_length bigint NOT NULL CHECK(artifact_length>0 AND artifact_length<=268435456),
 index_hash text NOT NULL CHECK(index_hash ~ '^[0-9a-f]{64}$'),
 assessment_revision_id uuid NOT NULL, assessment_hash text NOT NULL CHECK(assessment_hash ~ '^[0-9a-f]{64}$'),
 line_count integer NOT NULL CHECK(line_count BETWEEN 0 AND 10000),
 current_at_publish boolean NOT NULL, summary bytea NOT NULL CHECK(octet_length(summary)<=1048576),
 PRIMARY KEY(workspace_id,project_id,snapshot_id), UNIQUE(workspace_id,project_id,job_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.calculation_job_inputs(workspace_id,project_id,job_id)
);
CREATE TABLE IF NOT EXISTS carbon.assessment_states (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, assessment_revision_id uuid NOT NULL,
 state_hash text NOT NULL CHECK(state_hash ~ '^[0-9a-f]{64}$'), raw bytea NOT NULL CHECK(octet_length(raw)<=1048576),
 PRIMARY KEY(workspace_id,project_id,assessment_revision_id),
 FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['calculation_job_inputs','calculation_job_sources','calculation_job_reviews','calculation_lines','calculation_coverage_items','calculation_snapshots'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(3) ON CONFLICT DO NOTHING;
COMMIT;
