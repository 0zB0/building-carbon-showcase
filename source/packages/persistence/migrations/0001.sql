-- Applied explicitly by the pre-existing database owner, never API startup.
BEGIN;
SELECT pg_advisory_xact_lock(1840911, 1);
CREATE SCHEMA IF NOT EXISTS carbon;
CREATE TABLE IF NOT EXISTS carbon.schema_migrations (
    version integer PRIMARY KEY, applied_at timestamptz NOT NULL DEFAULT clock_timestamp()
);
CREATE TABLE IF NOT EXISTS carbon.workspaces (
    id uuid PRIMARY KEY, name text NOT NULL CHECK (length(name) BETWEEN 1 AND 200)
);
CREATE TABLE IF NOT EXISTS carbon.memberships (
    workspace_id uuid NOT NULL REFERENCES carbon.workspaces(id),
    actor_iss text NOT NULL CHECK (length(actor_iss) BETWEEN 1 AND 2048),
    actor_sub text NOT NULL CHECK (length(actor_sub) BETWEEN 1 AND 200),
    roles text[] NOT NULL CHECK (cardinality(roles)>0 AND roles <@ ARRAY[
        'reader','editor','reviewer','approver','issuer','workspace_admin']::text[]),
    active boolean NOT NULL DEFAULT true,
    PRIMARY KEY(workspace_id,actor_iss,actor_sub)
);
CREATE TABLE IF NOT EXISTS carbon.projects (
    workspace_id uuid NOT NULL REFERENCES carbon.workspaces(id), id uuid NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(), archived boolean NOT NULL DEFAULT false,
    PRIMARY KEY(workspace_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.library_records (
    workspace_id uuid NOT NULL REFERENCES carbon.workspaces(id),
    namespace text NOT NULL CHECK(namespace IN ('base','whole_life','quantity')),
    kind text NOT NULL, id uuid NOT NULL, content_hash text NOT NULL CHECK(content_hash ~ '^[0-9a-f]{64}$'),
    raw_bytes bytea NOT NULL, canonical_bytes bytea NOT NULL, projection jsonb NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    PRIMARY KEY(workspace_id,namespace,kind,id)
);
CREATE TABLE IF NOT EXISTS carbon.records (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL,
    namespace text NOT NULL CHECK(namespace IN ('base','whole_life','quantity')),
    kind text NOT NULL CHECK(length(kind) BETWEEN 1 AND 100), id uuid NOT NULL,
    content_hash text NOT NULL CHECK(content_hash ~ '^[0-9a-f]{64}$'),
    raw_bytes bytea NOT NULL CHECK(octet_length(raw_bytes)>0),
    canonical_bytes bytea NOT NULL CHECK(octet_length(canonical_bytes)>0),
    projection jsonb NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    PRIMARY KEY(workspace_id,project_id,namespace,kind,id),
    UNIQUE(workspace_id,project_id,namespace,kind,id,content_hash),
    FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.heads (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL,
    namespace text NOT NULL, slot_kind text NOT NULL, slot_id uuid NOT NULL,
    record_kind text NOT NULL, record_id uuid NOT NULL, content_hash text NOT NULL,
    generation bigint NOT NULL CHECK(generation>0),
    PRIMARY KEY(workspace_id,project_id,namespace,slot_kind,slot_id),
    FOREIGN KEY(workspace_id,project_id,namespace,record_kind,record_id,content_hash)
        REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
CREATE TABLE IF NOT EXISTS carbon.record_edges (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL,
    source_namespace text NOT NULL, source_kind text NOT NULL, source_id uuid NOT NULL, source_hash text NOT NULL,
    relation text NOT NULL CHECK(relation ~ '^[A-Za-z][A-Za-z0-9_.:-]{0,127}$'),
    target_namespace text NOT NULL, target_kind text NOT NULL, target_id uuid NOT NULL, target_hash text NOT NULL,
    PRIMARY KEY(workspace_id,project_id,source_namespace,source_kind,source_id,relation,target_namespace,target_kind,target_id),
    FOREIGN KEY(workspace_id,project_id,source_namespace,source_kind,source_id,source_hash)
      REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash),
    FOREIGN KEY(workspace_id,project_id,target_namespace,target_kind,target_id,target_hash)
      REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id,content_hash)
);
CREATE INDEX IF NOT EXISTS record_edges_target ON carbon.record_edges(workspace_id,project_id,target_namespace,target_kind,target_id);
CREATE TABLE IF NOT EXISTS carbon.artifacts (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL,
    sha256 text NOT NULL CHECK(sha256 ~ '^[0-9a-f]{64}$'),
    byte_length bigint NOT NULL CHECK(byte_length>=0),
    media_type text NOT NULL CHECK(length(media_type) BETWEEN 1 AND 200),
    visibility text NOT NULL DEFAULT 'restricted' CHECK(visibility IN ('restricted','workspace_members')),
    redistribution text NOT NULL DEFAULT 'unknown' CHECK(redistribution IN ('allowed','reference_only','unknown')),
    parent_namespace text NOT NULL, parent_kind text NOT NULL, parent_id uuid NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    PRIMARY KEY(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id,parent_namespace,parent_kind,parent_id)
        REFERENCES carbon.records(workspace_id,project_id,namespace,kind,id)
);
CREATE TABLE IF NOT EXISTS carbon.artifact_grants (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, artifact_id uuid NOT NULL,
    actor_iss text NOT NULL, actor_sub text NOT NULL, active boolean NOT NULL DEFAULT true,
    PRIMARY KEY(workspace_id,project_id,artifact_id,actor_iss,actor_sub),
    FOREIGN KEY(workspace_id,project_id,artifact_id) REFERENCES carbon.artifacts(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,actor_iss,actor_sub) REFERENCES carbon.memberships(workspace_id,actor_iss,actor_sub)
);
CREATE TABLE IF NOT EXISTS carbon.idempotency_records (
    workspace_id uuid NOT NULL REFERENCES carbon.workspaces(id),
    actor_iss text NOT NULL, actor_sub text NOT NULL,
    operation text NOT NULL CHECK(length(operation) BETWEEN 1 AND 200),
    target_id text NOT NULL CHECK(length(target_id) BETWEEN 1 AND 200),
    key text NOT NULL CHECK(length(key) BETWEEN 1 AND 200),
    request_hash text NOT NULL CHECK(request_hash ~ '^[0-9a-f]{64}$'),
    response bytea, http_status integer CHECK(http_status BETWEEN 200 AND 299),
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    CHECK((response IS NULL)=(http_status IS NULL)),
    PRIMARY KEY(workspace_id,actor_iss,actor_sub,operation,target_id,key)
);
CREATE TABLE IF NOT EXISTS carbon.jobs (
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, id uuid NOT NULL,
    actor_iss text NOT NULL, actor_sub text NOT NULL, kind text NOT NULL,
    payload bytea NOT NULL, input_hash text NOT NULL CHECK(input_hash ~ '^[0-9a-f]{64}$'),
    status text NOT NULL DEFAULT 'queued' CHECK(status IN ('queued','running','succeeded','failed','cancelled')),
    attempts integer NOT NULL DEFAULT 0 CHECK(attempts>=0), max_attempts integer NOT NULL CHECK(max_attempts BETWEEN 1 AND 20),
    fencing_generation bigint NOT NULL DEFAULT 0 CHECK(fencing_generation>=0),
    owner uuid, lease_until timestamptz,
    next_attempt_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    result bytea, error_code text, completed_owner uuid,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    PRIMARY KEY(workspace_id,project_id,id),
    FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id),
    CHECK((status='running')=(owner IS NOT NULL AND lease_until IS NOT NULL)),
    CHECK(status<>'succeeded' OR result IS NOT NULL)
);
CREATE INDEX IF NOT EXISTS jobs_claim ON carbon.jobs(next_attempt_at,created_at,id)
    WHERE status IN ('queued','running');
CREATE TABLE IF NOT EXISTS carbon.job_events (
    sequence bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, job_id uuid NOT NULL,
    kind text NOT NULL, data bytea NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    FOREIGN KEY(workspace_id,project_id,job_id) REFERENCES carbon.jobs(workspace_id,project_id,id)
);
CREATE INDEX IF NOT EXISTS job_events_reader ON carbon.job_events(workspace_id,project_id,job_id,sequence);
CREATE TABLE IF NOT EXISTS carbon.outbox (
    sequence bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    workspace_id uuid NOT NULL, project_id uuid NOT NULL, kind text NOT NULL,
    aggregate_id uuid NOT NULL, payload bytea NOT NULL,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(), delivered_at timestamptz,
    FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.audit_events (
    sequence bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    workspace_id uuid NOT NULL REFERENCES carbon.workspaces(id),
    actor_iss text NOT NULL, actor_sub text NOT NULL, project_id uuid,
    operation text NOT NULL, target_id text NOT NULL, content_hash text,
    created_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    FOREIGN KEY(workspace_id,project_id) REFERENCES carbon.projects(workspace_id,id)
);
CREATE TABLE IF NOT EXISTS carbon.backup_fences (
    id uuid PRIMARY KEY, started_at timestamptz NOT NULL DEFAULT clock_timestamp(),
    state text NOT NULL CHECK(state IN ('active','verified','abandoned')),
    manifest_hash text CHECK(manifest_hash ~ '^[0-9a-f]{64}$')
);
CREATE OR REPLACE FUNCTION carbon.reject_immutable_change() RETURNS trigger
LANGUAGE plpgsql AS $$ BEGIN RAISE EXCEPTION 'immutable record'; END $$;
DO $$ DECLARE name text; BEGIN
  FOREACH name IN ARRAY ARRAY['records','record_edges','library_records','artifacts','audit_events','job_events'] LOOP
    IF NOT EXISTS (SELECT FROM pg_trigger WHERE tgname='immutable_'||name AND tgrelid=('carbon.'||name)::regclass) THEN
      EXECUTE format('CREATE TRIGGER %I BEFORE UPDATE OR DELETE ON carbon.%I FOR EACH ROW EXECUTE FUNCTION carbon.reject_immutable_change()', 'immutable_'||name,name);
    END IF;
  END LOOP;
END $$;
INSERT INTO carbon.schema_migrations(version) VALUES(1) ON CONFLICT DO NOTHING;
COMMIT;
