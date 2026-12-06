-- Explicit owner migration, never executed by API/worker startup.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,13);
ALTER TABLE carbon.records DROP CONSTRAINT IF EXISTS records_namespace_check;
ALTER TABLE carbon.records ADD CONSTRAINT records_namespace_check
 CHECK(namespace IN('base','whole_life','quantity','epd_rt'));
CREATE TABLE IF NOT EXISTS carbon.epd_normalization_contexts (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL,
 content_hash text NOT NULL CHECK(content_hash ~ '^[0-9a-f]{64}$'),
 source_artifact_id uuid NOT NULL, source_sha256 text NOT NULL CHECK(source_sha256 ~ '^[0-9a-f]{64}$'),
 source_length bigint NOT NULL CHECK(source_length>0 AND source_length<=16777216),
 source_media_type text NOT NULL CHECK(length(source_media_type) BETWEEN 1 AND 80),
 import_kind text NOT NULL CHECK(import_kind IN('openepd','ilcd_epd')),
 profile_id uuid NOT NULL, profile_hash text NOT NULL CHECK(profile_hash ~ '^[0-9a-f]{64}$'),
 created_at timestamptz NOT NULL,
 namespace text GENERATED ALWAYS AS ('epd_rt'::text) STORED,
 kind text GENERATED ALWAYS AS ('Context'::text) STORED,
 PRIMARY KEY(workspace_id,project_id,id), UNIQUE(workspace_id,project_id,id,content_hash),
 FOREIGN KEY(workspace_id,project_id,namespace,kind,id,content_hash)
 REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash),
 FOREIGN KEY(workspace_id,project_id,source_artifact_id)
 REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE INDEX IF NOT EXISTS epd_normalization_source ON carbon.epd_normalization_contexts
 (workspace_id,project_id,source_artifact_id,id);
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_epd_normalization_contexts'
   AND tgrelid='carbon.epd_normalization_contexts'::regclass) THEN
  CREATE TRIGGER immutable_epd_normalization_contexts BEFORE UPDATE OR DELETE ON carbon.epd_normalization_contexts
   FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
 END IF;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(13) ON CONFLICT DO NOTHING;
COMMIT;
