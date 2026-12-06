# Native ingest acceptance boundary

The PDFium/IfcParse evidence profile is an implemented increment. It does not
close the approved whole-product ingest scope.

## Verified increment

`tests/document-parsers/validation.json` records the actual isolated C17 boundary,
hostile IPC, exact source/hash bindings, fixed helper process limits, crash,
timeout, oversized/invalid output, in-flight cancellation and recovery. The
exhaustive C17 owner-allocation sweeps cover 1,027 IFC and 449 PDF allocation
positions without a successful partial publication or tracked leak.

`tests/document-parsers/oci-validation.json` records actual separate native OCI
execution, deployed executable hashes, non-root/read-only/no-capability/NNP/
seccomp/loopback-only isolation, finite cgroups and a private spool-only mount.
`tests/base-import-jobs/native-validation.json` records actual C17/PostgreSQL
public upload, durable prepare, source Evidence, warning acknowledgment and
atomic accepted DatasetManifest publication, including the configured production
worker CLI and PostgreSQL restart. An accepted source dataset is not approval of
numeric quantities or environmental observations.

## Native sanitizer failure retained

`tests/document-parsers/native-sanitizer-diagnostic.json` is deliberately `FAIL`.
The first direct first-party ASan/UBSan/LSan IFC4 helper execution reports
3,919 bytes in 87 leaked allocations in pinned IfcOpenShell 0.9.0post1, including
`make_header_entity` and `make_pointer_type` from its parsing library. The exact
build, library hashes and full sanitizer output are retained. No suppression or
upstream leak-free claim is made.

Read-only source inspection found raw `instance_data*` ownership in
`src/ifcparse/express.h`, an empty `file::~file()` and a default `spf_header`
destructor in upstream commit `2744f8426bdef98a486406628a121298a5479690`.
The alternative `IFOPSH_SAFE_INSTANCE` branch contains a self-referential type
alias; enabling it is not a proven cleanup API. The deployed helper runs once
per document and exits under a 768 MiB address-space limit and finite container
memory/PIDs. Process exit reclaims its address space; it does not repair the
upstream ownership defect or convert the sanitizer failure to success.

## Required OCR work

Frozen requirements include:

- `docs/IMPLEMENTATION_DECISIONS.md:44,71`: local PDF/OCR remains in the approved
  full scope while paid AI calls are disabled.
- `docs/TECHNICAL_STACK.md:26` and `docs/adr/0001-c-backend.md:28`: PDFium plus the
  Tesseract C API in an isolated native process.
- `docs/INPUT_SPECIFICATION.md:225,232`: scanned-PDF support means a tested
  extraction adapter, with page/region locators and review.
- `docs/BUILD_SEQUENCE.md:83,87` and `docs/AI_PIPELINE.md:9,20`: OCR adds quality
  provenance on necessary pages; scans belong in the real evaluation set.

The manual path is required fallback behavior. It does not waive the OCR
adapter. Tesseract 5.5.4, Leptonica 1.87.0 and fixed English/Slovenian
`tessdata_fast` bytes are pinned separately in `ocr-dependencies.lock.json`.
The implemented boundary rasterizes only pages requiring OCR, caps canvas
dimensions and pixels, records engine/data hashes, confidence and pixel/page
bounds, and publishes warned source Evidence through the existing PDF locator.
It does not invent or approve any numeric observation.

`tests/document-parsers/ocr-oci-validation.json` records the actual OCR image and
source binding. `tests/base-import-jobs/ocr-validation.json` records actual
scanned-PDF upload, durable preparation and warning acknowledgment/atomic commit,
including the configured production worker CLI against the separate OCR service.
The controlled raster-only fixture has no text layer (independently checked with
Poppler), and its rendered page was visually inspected. The actual extraction
has one character error in 156 reference characters (0.641% CER), despite engine
mean confidence 94. The original misspelling is retained. This proves the bounded
OCR path on the controlled fixture; it is not a real manufacturer-EPD gold-set or
table/module/unit quality acceptance. Those remain separate B05 requirements.

The direct PDF/OCR sanitizer run keeps leak detection and halt-on-error enabled.
The codec-free Leptonica build emits nonfatal diagnostics because its optional
embedded bitmap font is stored as TIFF, and Tesseract's in-memory LSTM samples
request PNG serialization before Leptonica falls back to its built-in BMP
format. The proof retains the exact lines and accepts only the pinned sequence
for the clipped-image and controlled OCR fixtures, with the expected valid
results. Any other stderr or sanitizer finding fails the check. This does not
claim TIFF or PNG decoding support; PDFium supplies the OCR raster directly.

Primary dependency references are the
[Tesseract 5.5.4 release](https://github.com/tesseract-ocr/tesseract/releases/tag/5.5.4),
[Tesseract C API ownership/lifecycle](https://github.com/tesseract-ocr/tesseract/blob/5.5.4/include/tesseract/capi.h),
[Leptonica 1.87.0 release](https://github.com/DanBloomberg/leptonica/releases/tag/1.87.0)
and [the pinned language repository](https://github.com/tesseract-ocr/tessdata_fast/tree/87416418657359cb625c412a48b6e1d6d41c29bd).

## Verified IFC candidate and initial-model increment

`docs/INPUT_SPECIFICATION.md:229` requires IFC2X3/IFC4 STEP and limited IFCZIP.
`docs/BUILD_SEQUENCE.md:77,79` requires separately reviewable element, material
association and quantity results with exact source ownership. The contextual
adapter now produces frozen BASE ModelRevision, ElementRevision,
MaterialUseRevision and candidate QuantityObservation records from the actual
IfcOpenShell helper. Project application requirements and registry units come
from an exact sealed QI SupportContext published through the ordinary public
project resource API. Source SI prefix and dimension-checked conversion-based
units use exact decimal normalization; unresolved units never become zero.
Multiple source QTO alternatives produce an ambiguous nonnumeric material-use
placeholder. Inclusion remains unresolved and numeric approval is not inferred.

`tests/document-parsers/ifc-core-validation.json` is the source-bound PASS90
checkpoint, including hostile ZIP variants, exact source/container bindings,
IFC2X3/IFC4 material association candidates, normalized millimetre/foot quantities,
ambiguous units and exhaustive first-party C17 allocation failures. The measured
allocation boundaries are IFC 1,028, IFCZIP 1,164, contextual IFC core 4,560,
PDF 449 and OCR 151. This checkpoint predates the later public header comment
clarification and integration changes; it is not a claim about future sources.

`tests/document-parsers/ifc-core-oci-validation.json` is PASS78 against standalone
image `sha256:bc026fecb7d8f1972eb3a308963b9e33078693e5b501253e33b60fbdad663536`
(83,926,949 bytes), with exact deployed executable/source hashes and the same
read-only, no-network, non-root, spool-only isolation profile. Limited IFCZIP
accepts a single safe regular `.ifc` member under STORE/DEFLATE, exact CRC and
local/central metadata, with 16 MiB compressed/expanded bounds and no filesystem
extraction. A test-only container-variable cleanup failure is retained in
`ifc-core-oci-cleanup-diagnostic.json`; its corrected rerun passed all checks.

`tests/base-import-jobs/ifc4-validation.json`, `ifc2x3-validation.json` and
`ifczip-validation.json` each record PASS31 against that actual separate image,
with an independently initialized private PostgreSQL database, public upload and
project-context creation, durable C17 preparation, source/core record reads,
warning acknowledgment and atomic initial-model commit. Every proof records
unchanged bound sources, actual ELF hashes and ASan/UBSan/LSan on the first-party
backend. The immutable Project-to-ModelRevision edge and the single private
model head are checked after commit. Later IFC/IFCZIP imports remain reviewable
but blocked from implicit model replacement. The configured production worker
CLI processes a real scanned PDF through the separate service; database restart
preserves receipts. These are local checkpoints, not deployed acceptance.

## Required IFC work still open

A public inclusion/QTO interpretation command must explicitly choose an owned
source QTO and included/excluded physical scope, then publish new immutable
material-use/quantity-selection revisions and exact ordinary review decisions.
Unresolved candidates alone do not finish B04 and cannot pass mapping or scenario
calculation. Model replacement and cross-source physical identity reconciliation
also remain explicit unsupported operations.

IFC4.3 remains experimental under `docs/INPUT_SPECIFICATION.md:230`. Geometry and
georeferencing are not processed by this profile; this diagnostic does not erase
otherwise valid source quantities. The current 4,096 extraction-record and 512
BASE Evidence limits remain finite and do not demonstrate a 10,000-element IFC
ingestion path. General layer-fraction allocation and automatic product mapping
are not claimed. The retained upstream IFC LSan failure above remains unchanged.
