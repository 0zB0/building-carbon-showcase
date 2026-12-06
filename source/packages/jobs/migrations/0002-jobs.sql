-- Explicit owner migration for durable native workers. Never run at app startup.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,2);
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS idempotency_key text NOT NULL DEFAULT 'legacy-native-job';
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS updated_at timestamptz NOT NULL DEFAULT clock_timestamp();
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS progress_stage text NOT NULL DEFAULT 'queued';
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS completed_units bigint NOT NULL DEFAULT 0 CHECK(completed_units>=0);
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS total_units bigint CHECK(total_units>=0);
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS cancel_requested_at timestamptz;
ALTER TABLE carbon.jobs ADD COLUMN IF NOT EXISTS error_class text CHECK(error_class IN ('transient','permanent','access','limit','cancelled','unknown'));
CREATE TABLE IF NOT EXISTS carbon.job_attempts (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
    generation bigint NOT NULL CHECK(generation>0), attempt integer NOT NULL CHECK(attempt>0),
    owner uuid NOT NULL, started_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    heartbeat_at timestamptz NOT NULL DEFAULT clock_timestamp(), lease_until timestamptz NOT NULL,
    ended_at timestamptz, error_class text CHECK(error_class IN ('transient','permanent','access','limit','cancelled','unknown')),
    PRIMARY KEY(workspace_id,project_id,job_id,generation),
    FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
-- Typed references make queued inputs and completed private bundles visible to
-- backup/GC without parsing arbitrary job payloads. They grant no reader access.
CREATE TABLE IF NOT EXISTS carbon.job_artifacts (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
    role text NOT NULL CHECK(role IN ('source','input','prepared')),
    sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
    byte_length bigint NOT NULL CHECK(byte_length>0 AND byte_length<=67108864),
    PRIMARY KEY(workspace_id,project_id,job_id,role),
    FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.quantity_prepares (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
    job_id uuid NOT NULL, source_inventory_id uuid NOT NULL, dataset_id uuid NOT NULL,
    preview_hash text NOT NULL CHECK(preview_hash ~ '^[0-9a-f]{64}$'),
    inventory_id uuid NOT NULL, inventory_hash text NOT NULL CHECK(inventory_hash ~ '^[0-9a-f]{64}$'),
    dataset_revision_id uuid NOT NULL, dataset_hash text NOT NULL CHECK(dataset_hash ~ '^[0-9a-f]{64}$'),
    publication_hash text NOT NULL CHECK(publication_hash ~ '^[0-9a-f]{64}$'),
    artifact_sha256 text NOT NULL CHECK(artifact_sha256 ~ '^[0-9a-f]{64}$'),
    artifact_length bigint NOT NULL CHECK(artifact_length>0 AND artifact_length<=67108864),
    source_artifact_id uuid NOT NULL, source_hash text NOT NULL CHECK(source_hash ~ '^[0-9a-f]{64}$'),
    source_length bigint NOT NULL CHECK(source_length>=0 AND source_length<=10485760),
    expected_slot_etag text NOT NULL CHECK(expected_slot_etag ~ '^[0-9a-f]{64}$'),
    expected_project_id uuid NOT NULL, expected_project_hash text NOT NULL CHECK(expected_project_hash ~ '^[0-9a-f]{64}$'),
    options_hash text NOT NULL CHECK(options_hash ~ '^[0-9a-f]{64}$'),
    expires_at timestamptz NOT NULL, committable boolean NOT NULL,
    removed_targets bytea NOT NULL DEFAULT '[]'::bytea CHECK(octet_length(removed_targets)<=16777216),
    inventory_namespace text GENERATED ALWAYS AS ('quantity'::text) STORED,
    inventory_kind text GENERATED ALWAYS AS ('InventoryRevision'::text) STORED,
    dataset_namespace text GENERATED ALWAYS AS ('base'::text) STORED,
    dataset_kind text GENERATED ALWAYS AS ('DatasetManifest'::text) STORED,
    preview_kind text GENERATED ALWAYS AS ('ImportPreview'::text) STORED,
    PRIMARY KEY(workspace_id,project_id,import_id),
    FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id,inventory_namespace,inventory_kind,inventory_id,inventory_hash)
        REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash),
    FOREIGN KEY(workspace_id,project_id,dataset_namespace,dataset_kind,dataset_revision_id,dataset_hash)
        REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash),
    FOREIGN KEY(workspace_id,project_id,inventory_namespace,preview_kind,import_id,preview_hash)
        REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
-- Typed prepared records use their existing scoped immutable core/quantity
-- storage. Only a bounded descriptor references the large private FS bundle.
ALTER TABLE carbon.quantity_prepares ADD COLUMN IF NOT EXISTS removed_targets bytea NOT NULL DEFAULT '[]'::bytea CHECK(octet_length(removed_targets)<=16777216);
CREATE TABLE IF NOT EXISTS carbon.quantity_commit_receipts (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, import_id uuid NOT NULL,
    receipt_id uuid NOT NULL, receipt_hash text NOT NULL CHECK(receipt_hash ~ '^[0-9a-f]{64}$'),
    PRIMARY KEY(workspace_id,project_id,import_id),
    FOREIGN KEY(workspace_id,project_id,import_id) REFERENCES carbon.quantity_prepares(workspace_id,project_id,import_id)
);
CREATE OR REPLACE FUNCTION carbon.native_job_tracking() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
    IF (NEW.workspace_id,NEW.project_id,NEW.id,NEW.actor_iss,NEW.actor_sub,NEW.kind,NEW.payload,NEW.input_hash,NEW.max_attempts,NEW.created_at)
       IS DISTINCT FROM
       (OLD.workspace_id,OLD.project_id,OLD.id,OLD.actor_iss,OLD.actor_sub,OLD.kind,OLD.payload,OLD.input_hash,OLD.max_attempts,OLD.created_at) THEN
        RAISE EXCEPTION 'immutable job intent';
    END IF;
    IF NEW.idempotency_key IS DISTINCT FROM OLD.idempotency_key AND NOT
       (OLD.idempotency_key='legacy-native-job' AND OLD.status='queued' AND OLD.attempts=0 AND NEW.status='queued' AND NEW.attempts=0) THEN
        RAISE EXCEPTION 'immutable job idempotency';
    END IF;
    IF OLD.status IN ('succeeded','failed','cancelled') AND NEW.status<>OLD.status THEN
        RAISE EXCEPTION 'terminal job state';
    END IF;
    NEW.updated_at=clock_timestamp();
    IF TG_OP='UPDATE' AND OLD.status='running' AND (NEW.status<>'running' OR NEW.fencing_generation<>OLD.fencing_generation) THEN
        UPDATE carbon.job_attempts SET ended_at=clock_timestamp(),
            error_class=CASE WHEN NEW.status='succeeded' THEN NULL WHEN NEW.status='cancelled' THEN coalesce(NEW.error_class,'cancelled') ELSE coalesce(NEW.error_class,'transient') END
        WHERE workspace_id=OLD.workspace_id AND project_id=OLD.project_id AND job_id=OLD.id AND generation=OLD.fencing_generation AND ended_at IS NULL;
    END IF;
    IF NEW.status='running' THEN
        INSERT INTO carbon.job_attempts(workspace_id,project_id,job_id,generation,attempt,owner,lease_until)
        VALUES(NEW.workspace_id,NEW.project_id,NEW.id,NEW.fencing_generation,NEW.attempts,NEW.owner,NEW.lease_until)
        ON CONFLICT(workspace_id,project_id,job_id,generation) DO UPDATE SET heartbeat_at=clock_timestamp(),lease_until=EXCLUDED.lease_until;
    END IF;
    RETURN NEW;
END $$;
DROP TRIGGER IF EXISTS native_job_tracking ON carbon.jobs;
CREATE TRIGGER native_job_tracking BEFORE UPDATE ON carbon.jobs FOR EACH ROW EXECUTE FUNCTION carbon.native_job_tracking();
DROP TRIGGER IF EXISTS immutable_quantity_prepares ON carbon.quantity_prepares;
CREATE TRIGGER immutable_quantity_prepares BEFORE UPDATE OR DELETE ON carbon.quantity_prepares FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
DROP TRIGGER IF EXISTS immutable_quantity_commit_receipts ON carbon.quantity_commit_receipts;
CREATE TRIGGER immutable_quantity_commit_receipts BEFORE UPDATE OR DELETE ON carbon.quantity_commit_receipts FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
DROP TRIGGER IF EXISTS immutable_job_artifacts ON carbon.job_artifacts;
CREATE TRIGGER immutable_job_artifacts BEFORE UPDATE OR DELETE ON carbon.job_artifacts FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
INSERT INTO carbon.schema_migrations(version) VALUES(2) ON CONFLICT DO NOTHING;
COMMIT;
