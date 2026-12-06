BEGIN;
SELECT pg_advisory_xact_lock(1840911,12);
CREATE TABLE IF NOT EXISTS carbon.quantity_rebases (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL,
    scenario_id uuid NOT NULL,
    preview_hash text NOT NULL CHECK(preview_hash ~ '^[0-9a-f]{64}$'),
    committable boolean NOT NULL,
    request_hash text NOT NULL CHECK(request_hash ~ '^[0-9a-f]{64}$'),
    created_at timestamptz NOT NULL, expires_at timestamptz NOT NULL CHECK(expires_at>created_at),
    namespace text GENERATED ALWAYS AS ('quantity'::text) STORED,
    preview_kind text GENERATED ALWAYS AS ('RebasePreview'::text) STORED,
    PRIMARY KEY(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id,namespace,preview_kind,id,preview_hash)
      REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
CREATE INDEX IF NOT EXISTS quantity_rebases_discovery ON carbon.quantity_rebases(workspace_id,project_id,created_at DESC,id DESC);
CREATE TABLE IF NOT EXISTS carbon.quantity_rebase_sources (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, rebase_id uuid NOT NULL,
    artifact_id uuid NOT NULL, sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
    byte_length bigint NOT NULL CHECK(byte_length>=0),
    PRIMARY KEY(workspace_id,project_id,rebase_id,artifact_id),
    FOREIGN KEY(workspace_id,project_id,rebase_id) REFERENCES carbon.quantity_rebases(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id)
);
DROP TRIGGER IF EXISTS immutable_quantity_rebase_sources ON carbon.quantity_rebase_sources;
CREATE TRIGGER immutable_quantity_rebase_sources BEFORE UPDATE OR DELETE ON carbon.quantity_rebase_sources
 FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
CREATE TABLE IF NOT EXISTS carbon.quantity_rebase_receipts (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, rebase_id uuid NOT NULL,
    receipt_id uuid NOT NULL, receipt_hash text NOT NULL CHECK(receipt_hash ~ '^[0-9a-f]{64}$'),
    namespace text GENERATED ALWAYS AS ('quantity'::text) STORED,
    receipt_kind text GENERATED ALWAYS AS ('RebaseReceipt'::text) STORED,
    PRIMARY KEY(workspace_id,project_id,rebase_id), UNIQUE(workspace_id,project_id,receipt_id),
    FOREIGN KEY(workspace_id,project_id,rebase_id) REFERENCES carbon.quantity_rebases(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id,namespace,receipt_kind,receipt_id,receipt_hash)
      REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
DROP TRIGGER IF EXISTS immutable_quantity_rebases ON carbon.quantity_rebases;
CREATE TRIGGER immutable_quantity_rebases BEFORE UPDATE OR DELETE ON carbon.quantity_rebases
 FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
DROP TRIGGER IF EXISTS immutable_quantity_rebase_receipts ON carbon.quantity_rebase_receipts;
CREATE TRIGGER immutable_quantity_rebase_receipts BEFORE UPDATE OR DELETE ON carbon.quantity_rebase_receipts
 FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change();
INSERT INTO carbon.schema_migrations(version) VALUES(12) ON CONFLICT DO NOTHING;
COMMIT;
