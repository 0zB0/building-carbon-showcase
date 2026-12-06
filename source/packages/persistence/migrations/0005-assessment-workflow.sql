BEGIN;
SELECT pg_advisory_xact_lock(1840911,5);
-- A 10k assessment can pin up to 50k exact review IDs. Drafts remain small;
-- an approved workflow representation must not truncate this approval set.
ALTER TABLE carbon.assessment_states DROP CONSTRAINT IF EXISTS assessment_states_raw_check;
ALTER TABLE carbon.assessment_states ADD CONSTRAINT assessment_states_raw_check
 CHECK(octet_length(raw)>0 AND octet_length(raw)<=4194304);
CREATE INDEX IF NOT EXISTS calculation_review_page ON carbon.calculation_job_reviews
 (workspace_id,project_id,job_id,review_id);
CREATE TABLE IF NOT EXISTS carbon.assessment_state_history (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, assessment_revision_id uuid NOT NULL,
 state_version bigint NOT NULL CHECK(state_version>0),
 state_hash text NOT NULL CHECK(state_hash ~ '^[0-9a-f]{64}$'),
 raw bytea NOT NULL CHECK(octet_length(raw)>0 AND octet_length(raw)<=4194304),
 actor_iss text NOT NULL, actor_sub text NOT NULL,
 operation text NOT NULL CHECK(operation IN('created','transitioned')),
 command bytea CHECK(octet_length(command)<=4194304),
 PRIMARY KEY(workspace_id,project_id,assessment_revision_id,state_version),
 FOREIGN KEY(workspace_id,project_id,assessment_revision_id)
 REFERENCES carbon.assessment_states(workspace_id,project_id,assessment_revision_id)
);
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_assessment_state_history' AND tgrelid='carbon.assessment_state_history'::regclass) THEN
  CREATE TRIGGER immutable_assessment_state_history BEFORE UPDATE OR DELETE ON carbon.assessment_state_history
  FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
 END IF;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(5) ON CONFLICT DO NOTHING;
COMMIT;
