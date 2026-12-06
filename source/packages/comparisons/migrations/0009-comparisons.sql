-- Explicit owner migration after 0003. Snapshot bytes remain in the immutable FS.
BEGIN;
SELECT pg_advisory_xact_lock(1840911,9);
CREATE TABLE IF NOT EXISTS carbon.comparison_snapshots (
 workspace_id uuid NOT NULL, id uuid NOT NULL,
 baseline_project_id uuid NOT NULL, baseline_snapshot_id uuid NOT NULL,
 baseline_result_hash text NOT NULL CHECK(baseline_result_hash ~ '^[0-9a-f]{64}$'),
 alternative_project_id uuid NOT NULL, alternative_snapshot_id uuid NOT NULL,
 alternative_result_hash text NOT NULL CHECK(alternative_result_hash ~ '^[0-9a-f]{64}$'),
 comparison_hash text NOT NULL CHECK(comparison_hash ~ '^[0-9a-f]{64}$'),
 diff_hash text NOT NULL CHECK(diff_hash ~ '^[0-9a-f]{64}$'),
 artifact_sha256 text NOT NULL CHECK(artifact_sha256 ~ '^[0-9a-f]{64}$'),
 artifact_length bigint NOT NULL CHECK(artifact_length BETWEEN 1 AND 268435456),
 diff_sha256 text NOT NULL CHECK(diff_sha256 ~ '^[0-9a-f]{64}$'),
 diff_length bigint NOT NULL CHECK(diff_length BETWEEN 1 AND 268435456),
 request_hash text NOT NULL CHECK(request_hash ~ '^[0-9a-f]{64}$'),
 summary bytea NOT NULL CHECK(octet_length(summary) BETWEEN 1 AND 1048576),
 created_at timestamptz NOT NULL, actor_iss text NOT NULL, actor_sub text NOT NULL,
 PRIMARY KEY(workspace_id,id),
 FOREIGN KEY(workspace_id,baseline_project_id,baseline_snapshot_id)
  REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id),
 FOREIGN KEY(workspace_id,alternative_project_id,alternative_snapshot_id)
  REFERENCES carbon.calculation_snapshots(workspace_id,project_id,snapshot_id)
);
CREATE TABLE IF NOT EXISTS carbon.comparison_items (
 workspace_id uuid NOT NULL, comparison_id uuid NOT NULL,
 kind text NOT NULL CHECK(kind IN('coverage_alignment','omitted_baseline_scope_ids','omitted_alternative_scope_ids')),
 ordinal integer NOT NULL CHECK(ordinal BETWEEN 0 AND 499999),
 raw bytea NOT NULL CHECK(octet_length(raw) BETWEEN 1 AND 4194304),
 raw_sha256 text NOT NULL CHECK(raw_sha256 ~ '^[0-9a-f]{64}$'),
 PRIMARY KEY(workspace_id,comparison_id,kind,ordinal),
 FOREIGN KEY(workspace_id,comparison_id) REFERENCES carbon.comparison_snapshots(workspace_id,id)
);
DO $$ DECLARE name text; BEGIN
 FOREACH name IN ARRAY ARRAY['comparison_snapshots','comparison_items'] LOOP
  IF NOT EXISTS(SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
   EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
  END IF;
 END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(9) ON CONFLICT DO NOTHING;
COMMIT;
