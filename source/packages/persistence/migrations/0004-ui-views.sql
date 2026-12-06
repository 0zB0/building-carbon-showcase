-- Explicit owner operation. Bounded derived views never replace exact records.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,4);
CREATE TABLE IF NOT EXISTS carbon.record_views (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL,
 namespace text NOT NULL, record_kind text NOT NULL, record_id uuid NOT NULL,
 record_hash text NOT NULL CHECK(record_hash ~ '^[0-9a-f]{64}$'),
 view_kind text NOT NULL CHECK(view_kind IN ('ScenarioSummaryV1')),
 raw bytea NOT NULL CHECK(octet_length(raw)>0 AND octet_length(raw)<=1048576),
 raw_sha256 text NOT NULL CHECK(raw_sha256 ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,namespace,record_kind,record_id,view_kind),
 FOREIGN KEY(workspace_id,project_id,namespace,record_kind,record_id,record_hash)
 REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
DO $$ BEGIN
 IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_record_views' AND tgrelid='carbon.record_views'::regclass) THEN
  CREATE TRIGGER immutable_record_views BEFORE UPDATE OR DELETE ON carbon.record_views
  FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
 END IF;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(4) ON CONFLICT DO NOTHING;
COMMIT;
