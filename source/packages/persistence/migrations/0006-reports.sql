-- Explicit owner migration. No renderer, credential or identity provisioning.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,6);
CREATE TABLE IF NOT EXISTS carbon.report_job_inputs (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
 report_id uuid NOT NULL, snapshot_id uuid NOT NULL,
 result_hash text NOT NULL CHECK(result_hash ~ '^[0-9a-f]{64}$'),
 request bytea NOT NULL CHECK(octet_length(request)>0 AND octet_length(request)<=1048576),
 metadata bytea NOT NULL CHECK(octet_length(metadata)>0 AND octet_length(metadata)<=1048576),
 PRIMARY KEY(workspace_id,project_id,job_id), UNIQUE(workspace_id,project_id,report_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id)
);
CREATE TABLE IF NOT EXISTS carbon.report_states (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL, job_id uuid NOT NULL,
 snapshot_id uuid NOT NULL, result_hash text NOT NULL CHECK(result_hash ~ '^[0-9a-f]{64}$'),
 state_hash text NOT NULL CHECK(state_hash ~ '^[0-9a-f]{64}$'), state_version bigint NOT NULL CHECK(state_version>0),
 raw bytea NOT NULL CHECK(octet_length(raw)>0 AND octet_length(raw)<=4194304), created_at timestamptz NOT NULL,
 manifest_sha256 text NOT NULL CHECK(manifest_sha256 ~ '^[0-9a-f]{64}$'),
 manifest_length bigint NOT NULL CHECK(manifest_length>0 AND manifest_length<=16777216),
 PRIMARY KEY(workspace_id,project_id,id), UNIQUE(workspace_id,project_id,job_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.report_job_inputs(workspace_id,project_id,job_id),
 FOREIGN KEY(workspace_id,project_id,snapshot_id) REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id)
);
CREATE TABLE IF NOT EXISTS carbon.report_state_history (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, report_id uuid NOT NULL,
 state_version bigint NOT NULL CHECK(state_version>0), state_hash text NOT NULL CHECK(state_hash ~ '^[0-9a-f]{64}$'),
 raw bytea NOT NULL CHECK(octet_length(raw)>0 AND octet_length(raw)<=4194304), actor_iss text NOT NULL, actor_sub text NOT NULL,
 operation text NOT NULL CHECK(operation IN('generated','issued','superseded','withdrawn')),
 command bytea CHECK(octet_length(command)<=1048576), PRIMARY KEY(workspace_id,project_id,report_id,state_version),
 FOREIGN KEY(workspace_id,project_id,report_id) REFERENCES carbon.report_states(workspace_id,project_id,id)
);
ALTER TABLE carbon.report_states ADD COLUMN IF NOT EXISTS bundle_sha256 text
 CHECK(bundle_sha256 IS NULL OR bundle_sha256 ~ '^[0-9a-f]{64}$');
ALTER TABLE carbon.report_states ADD COLUMN IF NOT EXISTS bundle_length bigint
 CHECK(bundle_length IS NULL OR bundle_length BETWEEN 1 AND 268435456);
ALTER TABLE carbon.report_states ADD COLUMN IF NOT EXISTS bundle_unavailable_code text
 CHECK(bundle_unavailable_code IS NULL OR length(bundle_unavailable_code) BETWEEN 1 AND 63);
CREATE OR REPLACE FUNCTION carbon.report_state_guard() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
 IF TG_OP='DELETE' THEN RAISE EXCEPTION 'immutable report publication'; END IF;
 IF (NEW.workspace_id,NEW.project_id,NEW.id,NEW.job_id,NEW.snapshot_id,NEW.result_hash,
     NEW.created_at,NEW.manifest_sha256,NEW.manifest_length,NEW.bundle_sha256,NEW.bundle_length,
     NEW.bundle_unavailable_code)
 IS DISTINCT FROM
    (OLD.workspace_id,OLD.project_id,OLD.id,OLD.job_id,OLD.snapshot_id,OLD.result_hash,
     OLD.created_at,OLD.manifest_sha256,OLD.manifest_length,OLD.bundle_sha256,OLD.bundle_length,
     OLD.bundle_unavailable_code) OR NEW.state_version<>OLD.state_version+1 THEN
  RAISE EXCEPTION 'immutable report content or invalid workflow version';
 END IF;
 RETURN NEW;
END $$;
DROP TRIGGER IF EXISTS report_state_guard ON carbon.report_states;
CREATE TRIGGER report_state_guard BEFORE UPDATE OR DELETE ON carbon.report_states
 FOR EACH ROW EXECUTE FUNCTION carbon.report_state_guard();
CREATE TABLE IF NOT EXISTS carbon.report_artifacts (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, report_id uuid NOT NULL,
 artifact_id uuid NOT NULL, format text NOT NULL CHECK(format IN('pdf','csv','portable_json')),
 sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
 byte_length bigint NOT NULL CHECK(byte_length BETWEEN 1 AND 268435456),
 PRIMARY KEY(workspace_id,project_id,report_id,format), UNIQUE(workspace_id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,report_id) REFERENCES carbon.report_states(workspace_id,project_id,id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['report_job_inputs','report_state_history','report_artifacts'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(6) ON CONFLICT DO NOTHING;
COMMIT;
