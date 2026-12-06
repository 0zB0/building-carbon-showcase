-- Explicit owner migration. Never executed by API/worker startup.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,7);
CREATE TABLE IF NOT EXISTS carbon.base_import_intents (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
 prepare_job_id uuid NOT NULL, dataset_id uuid NOT NULL, prepared_revision_id uuid NOT NULL,
 project_revision_id uuid NOT NULL, project_hash text NOT NULL CHECK(project_hash ~ '^[0-9a-f]{64}$'),
 import_kind text NOT NULL CHECK(import_kind IN('epd_pdf','openepd','ilcd_epd','ifc')),
 expires_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,import_id), UNIQUE(workspace_id,project_id,prepare_job_id),
 UNIQUE(workspace_id,project_id,dataset_id),
 FOREIGN KEY(workspace_id,project_id,prepare_job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.base_import_sources (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
 ordinal integer NOT NULL CHECK(ordinal>=0 AND ordinal<8), artifact_id uuid NOT NULL,
 sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
 byte_length bigint NOT NULL CHECK(byte_length>0 AND byte_length<=16777216),
 media_type text NOT NULL CHECK(length(media_type) BETWEEN 1 AND 80),
 PRIMARY KEY(workspace_id,project_id,import_id,ordinal),
 UNIQUE(workspace_id,project_id,import_id,artifact_id),
 FOREIGN KEY(workspace_id,project_id,import_id) REFERENCES carbon.base_import_intents(workspace_id,project_id,import_id),
 FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.base_import_prepares (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
 preview_hash text NOT NULL CHECK(preview_hash ~ '^[0-9a-f]{64}$'),
 dataset_revision_id uuid NOT NULL, dataset_hash text NOT NULL CHECK(dataset_hash ~ '^[0-9a-f]{64}$'),
 committable boolean NOT NULL,
 PRIMARY KEY(workspace_id,project_id,import_id),
 FOREIGN KEY(workspace_id,project_id,import_id) REFERENCES carbon.base_import_intents(workspace_id,project_id,import_id)
);
CREATE TABLE IF NOT EXISTS carbon.base_import_commits (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
 job_id uuid NOT NULL, accepted_revision_id uuid NOT NULL, project_revision_id uuid NOT NULL,
 committed_at timestamptz NOT NULL,
 PRIMARY KEY(workspace_id,project_id,job_id),
 FOREIGN KEY(workspace_id,project_id,import_id) REFERENCES carbon.base_import_prepares(workspace_id,project_id,import_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.base_import_receipts (
 workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
 job_id uuid NOT NULL, dataset_revision_id uuid NOT NULL,
 dataset_hash text NOT NULL CHECK(dataset_hash ~ '^[0-9a-f]{64}$'),
 project_revision_id uuid NOT NULL, project_hash text NOT NULL CHECK(project_hash ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,project_id,import_id),
 FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.base_import_commits(workspace_id,project_id,job_id)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['base_import_intents','base_import_sources','base_import_prepares','base_import_commits','base_import_receipts'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(7) ON CONFLICT DO NOTHING;
COMMIT;
