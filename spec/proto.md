# Back-End Interface Specification

## 1. Overview

The GUI and the back end run in one process. The back end is a C++ library, the engine
(`backend/include/engine.h`), and the GUI calls its methods directly. This document is the
normative description of those calls and of the messages that they take and give. The engine's
structure is in `spec/backend.md`, and the GUI's use of it is in `spec/frontend.md`.

- The messages are defined in `proto/service.proto`, package `kustavi`, and generated as C++
  classes. They are plain values: nothing is serialized or sent between processes. The file keeps
  protobuf for its `oneof` events and for the saved session state.
- The engine's methods are named after the operations below in `snake_case`, such as
  `scan_folder` for `ScanFolder`. A unary call takes its request and fills its response. A
  streaming call takes a request context and an event writer, and runs its pass on the calling
  thread, handing each event to the writer. Every call returns a `status`.
- The engine serves exactly one folder at a time ("the session"). `scan_folder` starts the
  session; every other call requires an active session and operates on it. Calling one before a
  scan, or starting a pass while a pass is running, fails with `failed_precondition`.

## 2. Calling Convention & Lifecycle

- A streaming call blocks the thread that makes it until the pass ends. The caller runs it on a
  thread of its own. The GUI's `engine_client` does this for each call.
- At most one pass (scan, quality, junk, similar, trips, repair, video, commit) runs at a time.
  The GUI enforces this with its linear wizard; the engine rejects a second concurrent pass with
  `failed_precondition`. `ensure_model` is exempt and may run beside the scan. The unary calls may
  run beside a pass.
- Cancellation: another thread calls `cancel` on the request context, or the event writer returns
  false. The pass must stop producing new work within 2 s, including aborting in-flight LLM
  inference, and the call returns `cancelled`. A cancelled call is not an error for the GUI, and
  its stream ends without a complete event.
- The engine has no shutdown call. Destroying it after its calls have returned releases the
  session database. The session's working-image cache stays on disk with the session.

## 3. Conventions

- **Image id** — the path of the image relative to the session folder,
  using `/` as separator (e.g. `2024/paris/IMG_0001.jpg`). Stable for the
  lifetime of the session; all result messages reference images by id.
- **Timestamps** — milliseconds since the Unix epoch, `int64`.
- **GPS** — decimal degrees, WGS84, `(latitude, longitude)`.
- **Optional metadata** — fields that may be missing (taken, gps) are
  proto3 `optional` so presence is meaningful; unset when the data is
  unavailable.
- **Event streams** — every pass stream ends with a `*Complete` event on
  success. Failure is signaled by a status other than `ok` (with a
  human-readable message); the GUI does not parse error events.
  Cancellation ends the stream without a complete event.
- **Thumbnails** — JPEG, ≤ 256 px on the long edge. The file at
  `ImageMeta.thumbnail_path` must be fully written before the
  `ImageMeta` event is emitted. Thumbnail paths are valid for the
  lifetime of the session.
- **Status codes** — `invalid_argument` (bad paths/values),
  `not_found` (folder missing), `failed_precondition` (no session, pass
  already running, model missing), `internal` (processing failure),
  `cancelled` (caller cancel).
- The back end never modifies, moves, or deletes source files. `Commit`
  only copies.

## 4. The Messages

The `service` block lists the engine's calls and is documentation: `proto/service.proto` holds the
messages only.

```proto
syntax = "proto3";

package kustavi;

service Kustavi {
  // --- lifecycle -------------------------------------------------------
  rpc GetInfo(GetInfoRequest) returns (GetInfoResponse);

  // --- pass 1: scan & thumbnails ---------------------------------------
  rpc ScanFolder(ScanFolderRequest) returns (stream ScanEvent);

  // --- pass 2: blur / exposure -----------------------------------------
  rpc RunQualityPass(RunQualityPassRequest) returns (stream QualityEvent);
  rpc PreviewQualityThresholds(PreviewQualityThresholdsRequest)
      returns (PreviewQualityThresholdsResponse);

  // --- pass 3: junk (vision LLM) ----------------------------------------
  rpc EnsureModel(EnsureModelRequest) returns (stream ModelEvent);
  rpc RunJunkPass(RunJunkPassRequest) returns (stream JunkEvent);

  // --- pass 4: similar images -------------------------------------------
  rpc RunSimilarPass(RunSimilarPassRequest) returns (stream SimilarEvent);

  // --- metadata repair ---------------------------------------------------
  rpc RunRepairPass(RunRepairPassRequest) returns (stream RepairEvent);

  // --- pass 5: trips -----------------------------------------------------
  rpc RunTripsPass(RunTripsPassRequest) returns (stream TripsEvent);

  // --- pass 6: commit ----------------------------------------------------
  rpc Commit(CommitRequest) returns (stream CommitEvent);
  rpc EstimateCommit(CommitRequest) returns (EstimateCommitResponse);

  // --- trash -------------------------------------------------------------
  rpc TrashImages(TrashImagesRequest) returns (TrashImagesResponse);
}

// --- lifecycle ---------------------------------------------------------

message GetInfoRequest {}

message GetInfoResponse {
  string version = 1;              // back end version
  repeated string supported_formats = 2;  // lowercase extensions, e.g. "jpg"
  string model_name = 3;           // vision model used by the junk pass
}


// --- shared -------------------------------------------------------------

message GpsPoint {
  double latitude = 1;
  double longitude = 2;
}

message ImageMeta {
  string id = 1;               // relative path from the session folder
  string path = 2;             // absolute path to the original file
  string name = 3;             // file name
  uint32 width = 4;
  uint32 height = 5;
  uint64 size_bytes = 6;
  optional int64 taken_unix_ms = 7;
  optional GpsPoint gps = 8;
  string thumbnail_path = 9;   // absolute path, written before emit
}

// --- pass 1: scan --------------------------------------------------------

message ScanFolderRequest {
  string folder = 1;           // absolute path to the source folder
  bool recursive = 2;          // include subfolders
}

message ScanEvent {
  oneof event {
    ScanProgress progress = 1;
    ImageMeta image = 2;
    ScanComplete complete = 3;
  }
}

message ScanProgress {
  uint32 files_seen = 1;
  uint32 images_found = 2;
  string current_path = 3;
}

message ScanComplete {
  uint32 images = 1;
  uint32 skipped_files = 2;    // non-image files
  repeated string errors = 3;  // unreadable image files: "<id>: <reason>"
}

// --- pass 2: quality -------------------------------------------------------

message RunQualityPassRequest {}

message QualityEvent {
  oneof event {
    QualityProgress progress = 1;
    QualityFlag flag = 2;      // emitted for flagged images only
    QualityComplete complete = 3;
  }
}

message QualityProgress {
  uint32 done = 1;
  uint32 total = 2;
}

enum QualityReason {
  QUALITY_REASON_UNSPECIFIED = 0;
  BLURRY = 1;
  UNDER_EXPOSED = 2;
  OVER_EXPOSED = 3;
}

message QualityFlag {
  string image_id = 1;
  repeated QualityReason reasons = 2;  // one or more
  double sharpness = 3;      // Laplacian variance; higher = sharper
  double exposure_score = 4; // 0..1; 0.5 = ideal, lower = worse balance
}

message PreviewQualityThresholdsRequest {
  RunQualityPassRequest thresholds = 1;
  repeated string scope_image_ids = 2;  // count only these images (empty = all)
}

message PreviewQualityThresholdsResponse {
  uint32 flagged = 1;       // photos with at least one reason
  uint32 blurry = 2;
  uint32 under_exposed = 3;
  uint32 over_exposed = 4;
  uint32 total = 5;         // photos with stored metrics
}

message QualityComplete {
  uint32 flagged = 1;
  uint32 total = 2;
}

// --- pass 3: model + junk ---------------------------------------------------

message EnsureModelRequest {}

message ModelEvent {
  oneof event {
    ModelReady ready = 1;
    ModelDownloadProgress progress = 2;
  }
}

message ModelReady {
  string model_name = 1;
  uint64 size_bytes = 2;
}

message ModelDownloadProgress {
  uint64 done_bytes = 1;
  uint64 total_bytes = 2;
  double speed_bps = 3;
}

message RunJunkPassRequest {
  repeated string skip_image_ids = 1; // already marked for deletion upstream
}

message JunkEvent {
  oneof event {
    JunkProgress progress = 1;
    JunkFlag flag = 2;         // emitted for junk images only
    JunkComplete complete = 3;
  }
}

message JunkProgress {
  uint32 done = 1;
  uint32 total = 2;
}

message JunkFlag {
  string image_id = 1;
  string reason = 2;    // short classification, e.g. "screenshot", "scan"
  double confidence = 3;  // 0..1
}

message JunkComplete {
  uint32 flagged = 1;
  uint32 total = 2;
}

// --- pass 4: similar -----------------------------------------------------------

message RunSimilarPassRequest {
  repeated string skip_image_ids = 1; // already marked for deletion upstream
}

message SimilarEvent {
  oneof event {
    SimilarProgress progress = 1;
    SimilarGroup group = 2;
    SimilarComplete complete = 3;
  }
}

message SimilarProgress {
  uint32 done = 1;
  uint32 total = 2;
}

message SimilarGroup {
  uint32 id = 1;                       // stable index within the run
  repeated string image_ids = 2;       // members, best-first
  string recommended_keep_id = 3;
  repeated double member_scores = 4;   // "bestness", parallel to image_ids
}

message SimilarComplete {
  uint32 groups = 1;
  uint32 total_images = 2;
}

// --- pass 5: trips ----------------------------------------------------------------

message RunTripsPassRequest {
  int32 max_gap_hours = 1;    // time gap that ends an away trip (default 48)
  int32 max_distance_km = 2;  // centroid drift that ends an away trip (default 300)
  int32 home_radius_km = 3;   // distance from a home cluster that counts as away (default 15)
  int32 leg_radius_km = 4;    // GPS jump that starts a new leg within a trip (default 25)
}

message TripsEvent {
  oneof event {
    TripsProgress progress = 1;
    Trip trip = 2;
    TripsComplete complete = 3;
  }
}

message TripsProgress {
  uint32 done = 1;
  uint32 total = 2;
}

message Trip {
  uint32 id = 1;
  int64 start_unix_ms = 2;
  int64 end_unix_ms = 3;
  repeated string image_ids = 4;  // chronological order
  optional GpsPoint centroid = 5; // mean of members with GPS; unset if none
  optional string folder = 6;     // display folder name for grouping trips
  string folder_slug = 7;         // filesystem-safe form of folder (commit layout)
  string place_name = 8;          // dominant place ("Italy"); empty without geo
  repeated TripLeg legs = 9;      // contiguous stays; one entry unless the trip has legs
  bool is_home = 10;              // photos taken near a detected home cluster
}

message TripLeg {
  string place_name = 1;          // "Rome, Italy"; empty without geo
  string slug = 2;                // filesystem-safe; unique within the trip
  repeated string image_ids = 3;  // chronological order
  optional GpsPoint centroid = 4; // mean of members with GPS; unset if none
}

message TripsComplete {
  uint32 trips = 1;
  uint32 unassigned = 2;  // images without a usable timestamp
}

// --- metadata repair ------------------------------------------------------------------

message CameraOffset {
  string camera = 1;           // as reported in ClockOffsetSuggestion.camera
  int32 offset_minutes = 2;    // added to every EXIF time from that camera
}

message RunRepairPassRequest {
  repeated CameraOffset apply_offsets = 1;  // accepted corrections; empty removes earlier ones
  int32 gps_window_minutes = 2;             // default 10
}

message RepairEvent {
  oneof event {
    RepairProgress progress = 1;
    MetadataRepair repair = 2;
    ClockOffsetSuggestion offset = 3;
    RepairComplete complete = 4;
  }
}

message RepairProgress { uint32 done = 1; uint32 total = 2; }

message MetadataRepair {
  string image_id = 1;
  optional int64 taken_unix_ms = 2;
  optional GpsPoint gps = 3;
  string date_source = 4;  // "exif" | "exif+offset" | "filename" | "modified"
  string gps_source = 5;   // "exif" | "inferred"
}

message ClockOffsetSuggestion {
  string camera = 1;
  int32 offset_minutes = 2;
  uint32 photos = 3;
  uint32 matched = 4;
  uint32 matched_unshifted = 5;
  bool applied = 6;
}

message RepairComplete {
  uint32 dates_from_filename = 1;
  uint32 dates_from_modified_time = 2;
  uint32 dates_shifted = 3;
  uint32 gps_filled = 4;
}

// --- pass 6: commit ------------------------------------------------------------------

message CommitRequest {
  string destination = 1;        // absolute path; created if missing
  repeated string keep_ids = 2;  // image ids to copy
  map<string, string> folder_for_id = 3;  // optional per-image destination sub-path (trip/leg slug)
  bool merge_existing = 4;       // destination is an existing library (see Commit semantics)
}

message EstimateCommitResponse {
  uint64 total_bytes = 1;      // every kept file with its related files
  uint64 new_bytes = 2;        // bytes a commit would write
  uint32 already_present = 3;  // items a commit would not copy
  bool free_bytes_known = 4;
  uint64 free_bytes = 5;       // space available at the destination
  bool fits = 6;               // new_bytes <= free_bytes (true when unknown)
}

message CommitEvent {
  oneof event {
    CommitProgress progress = 1;
    CommitComplete complete = 2;
  }
}

message CommitProgress {
  uint32 done = 1;
  uint32 total = 2;
  string current_name = 3;
}

message CommitComplete {
  uint32 copied = 1;
  uint32 skipped = 2;        // name collisions (different content)
  uint32 companions = 4;     // related files copied with their item
  uint32 already_present = 5; // skipped: destination already held the item (merge_existing)
  repeated string errors = 3;  // "<id>: <reason>"
}
```

```proto
message TrashImagesRequest {
  repeated string image_ids = 1;
}

message TrashFailure {
  string image_id = 1;
  string message = 2;  // why the photo stayed, or which related file stayed
}

message TrashImagesResponse {
  repeated string trashed_ids = 1;   // now in the Trash, no longer in the session
  repeated TrashFailure failures = 2;
  uint64 trashed_bytes = 3;          // moved photos and related files
}
```

`ImageMeta` also carries `date_source` (field 12) and `gps_source` (field 13).
`GetSessionResultsResponse.trashed_count` (field 17) counts the photos the
session moved to the Trash.

## 5. Method Semantics

### GetInfo

No preconditions. Returns the back-end version, the list of supported
image formats, and the configured vision model name. The GUI calls this
as a check that the engine answers.

### ScanFolder

Starts (or replaces) the session. Preconditions: no pass currently
running.

- Walks `folder` (recursively if `recursive`), reading EXIF
  (timestamp, GPS) and generating a thumbnail for every image of a
  supported format.
- Supported formats (minimum): `jpg`, `jpeg`, `png`, `heic`, `heif`,
  `webp`, `tiff`, `tif`, `bmp`, `gif` (first frame). RAW formats are out
  of scope.
- Emits `ScanProgress` periodically (at least once per 250 files), one
  `ImageMeta` per image (in walk order, thumbnail written to disk first),
  then `ScanComplete`.
- Unreadable image files are not emitted as `ImageMeta`; they are counted
  in `ScanComplete.errors` as `"<id>: <reason>"`.
- A new `ScanFolder` discards the previous session's index and cache.

### Trip edits
`SaveSessionStateRequest.trip_edits` stores the GUI's hand edits to the trips
layout as one string, and `GetSessionResultsResponse.trip_edits` returns it
unchanged. The back end does not parse it. An empty string clears the saved
edits; leaving the field unset keeps them.

### Batch scope (quality, junk, similar, video)
`RunQualityPassRequest`, `RunJunkPassRequest`, `RunSimilarPassRequest` and
`RunVideoPassRequest` accept `scope_image_ids` and `batch_key`. A non-empty
`scope_image_ids` limits the run to those images: others are neither analyzed
nor counted in progress or completion totals. An empty scope covers the whole
session. When `batch_key` is set, finishing the run records a per-batch
completion that `GetSessionResults` returns in `completed_batch_passes` as
`"<step>:<batch_key>"` (step is the WizardStep index of the pass), and the
session-wide `*_done` flag is left unchanged. A similar-pass run replaces the
stored groups that touch its scope (all groups when unscoped) and numbers new
groups after the highest stored group id, so ids stay unique across batches.
Groups are formed only among in-scope images.

### RunQualityPass

Preconditions: active session; no pass running.

- Computes, for every image: sharpness (Laplacian variance) and an
  exposure score from the luminance histogram.
- Thresholds for flagging are the back end's (documented in
  `spec/backend.md`); the GUI is unaware of them.
- Emits `QualityFlag` for flagged images only (with the metric values so
  the GUI can display them), `QualityProgress` along the way, and
  `QualityComplete` (flagged/total counts).
- Deterministic: re-running after a cancel produces the same results.

### PreviewQualityThresholds
Read-only. Applies the given thresholds to the metrics the quality pass
stored for the session and returns how many photos would be flagged, in
total and per reason. No image is re-analyzed. Requires an active session
with a completed quality pass; `INVALID_ARGUMENT` when a threshold is out of
range. The GUI calls it as the quality sliders move.

### EnsureModel

Idempotent; the only method that may download from the network.

- If a valid model file already exists (size + checksum verified),
  emits `ModelReady` immediately and closes the stream.
- Otherwise downloads the model's weights from the configured
  Hugging Face URL (back end's responsibility) and emits
  `ModelDownloadProgress` at least every 0.5 s (with `total_bytes` known
  once the Content-Length is available; 0 if unknown), then
  `ModelReady`.
- Failure (network error, checksum mismatch, disk full): the stream ends
  with status `INTERNAL` and a human-readable message; no `ModelReady`
  is emitted. Partial downloads are resumed or restarted at the back
  end's discretion.
- If the client cancels the stream, the back end may stop or continue
  the download; the next `EnsureModel` call resumes or restarts it.
- The model is stored in the platform application-data directory under a
  `kustavi` subdirectory (e.g. `~/Library/Application Support/kustavi`
  on macOS, `%APPDATA%\kustavi` on Windows,
  `$XDG_DATA_HOME/kustavi` on Linux). The GUI never touches these files.

### RunJunkPass

Preconditions: active session; model present (else `FAILED_PRECONDITION`
— the GUI always calls `EnsureModel` first); no pass running.

- Runs the local vision LLM over every image and asks whether it is a
  real-world photograph. The prompt and model are the back end's
  concern; the GUI only consumes the results.
- Skips any image whose id is in `skip_image_ids` (already marked for
  deletion during the quality or duplicates step) and any image that
  already carries a `junk_flags` row; both still count toward progress.
  Runs after the quality and duplicates passes.
- Emits `JunkFlag` for images classified as non-photographs, with a
  short `reason` (e.g. "screenshot", "scan", "meme", "non-photograph")
  and `confidence`, then `JunkComplete`.
- Must observe cancellation within ~1 s (abort in-flight inference).
- Deterministic for a given model and image.

### RunSimilarPass

Preconditions: active session; no pass running.

- Skips any image whose id is in `skip_image_ids` (already marked for
  deletion in the quality step): it is excluded from grouping, scoring,
  and keeper selection. A group left with fewer than 2 members after the
  exclusion is not emitted.
- Groups near-duplicate images (size ≥ 2) using perceptual similarity
  (perceptual hashing and/or color histograms; feature matching for
  borderline cases — algorithm is the back end's concern).
- For each group, selects the recommended keeper by a composite "best"
  score combining sharpness (Laplacian), color-balance (gray-world white
  balance neutrality), and face quality (faces present and in focus,
  eyes open, no red-eye) when faces are present. `member_scores` are
  these composite scores, best-first, parallel to `image_ids`.
- Emits one `SimilarGroup` per group, then `SimilarComplete`.
- Deterministic: re-running produces the same groups and scores.

### RunTripsPass

Preconditions: active session; no pass running. Re-runnable at any time
(the GUI re-clusters when the user changes thresholds).

- Considers only images with a usable `taken` timestamp; the rest are
  counted in `unassigned`.
- **Home detection.** The GPS photos are binned onto a ~11 km grid; a cell
  is a "home" when it is dense (≥ 5 photos or ≥ 5% of all GPS photos) AND
  its photos recur across the archive — spanning ≥ 7 days of wall-clock
  time and ≥ 50% of the whole timeline. Several homes are allowed
  (home, work, a relative's place). An archive with no such cell (a pure
  travel dump) has no home, so every cluster is a trip.
- **Away segmentation.** Walking in time order, a photo is *away* when it
  has GPS and lies farther than `home_radius_km` from every home (a photo
  without GPS inherits the previous photo's state). A run of away photos
  is one trip while the time gap stays `≤ max_gap_hours` AND the running
  trip centroid has not drifted past `max_distance_km` (the drift guard
  breaks clusters glued together by clock skew; ordinary travel does not
  trip it). At-home photos are bucketed by calendar month into `is_home`
  trips.
- **Legs.** Each trip is split into contiguous `TripLeg`s whenever GPS
  jumps past `leg_radius_km` from the current leg centroid (Rome → Florence
  → Venice; a revisit is a fresh leg).
- **Naming.** When the bundled GeoNames table (`backend/data/cities.tsv`)
  is present, each leg centroid is reverse-geocoded to "City, Country" and
  the trip `folder` becomes e.g. `"Rome, Italy · April 2026"`, or
  `"Italy · April 2026 (Rome, Florence, …)"` for a multi-leg trip;
  `folder_slug` is the filesystem-safe form used by the commit layout.
  Without the table, `folder` falls back to `"Month Year"`.
- Emits one `Trip` per cluster (ids in chronological order, with start,
  end, centroid/legs/folder/place_name when derivable), then
  `TripsComplete`.
- Metadata-only work: must complete in well under a second for a
  50,000-image session; `TripsProgress` is emitted for uniformity.

### RunRepairPass

Preconditions: active session; no pass running. Run after `ScanFolder` and
before `RunTripsPass`; it does not change the wizard step.

Repairs the date and position the trips pass reads, writing the results back
to the session index. Every run starts from the values read at scan time
(`taken_exif_ms`, EXIF GPS), so re-running is idempotent.

- **Dates.** EXIF time, else a date in the file name (`IMG_20190704_123456`,
  `PXL_…`, `WhatsApp Image 2019-07-04 at 12.34.56`, `Screenshot_…`; a name
  with only a date gets 12:00), else the file modification time. The source is
  reported as `date_source`.
- **Camera clock offsets.** Cameras are identified by EXIF Make + Model.
  Cameras whose photos mostly carry GPS (phones) are the reference clock. For
  every other camera with at least 10 EXIF-timed photos, whole-minute shifts
  within ±14 h are scored by how many of its photos fall within 5 minutes of a
  reference photo; the best shift is snapped to a quarter hour when it scores
  within 10%. A `ClockOffsetSuggestion` is emitted when the shift covers at
  least 40% of the camera's photos, beats no shift by at least a quarter of
  them, and clearly exceeds the typical shift (so a reference that shoots all
  day never yields a suggestion). Suggestions are never applied on their own:
  the client sends accepted ones in `apply_offsets`, which shifts that
  camera's EXIF times (`date_source = "exif+offset"`) before GPS is filled.
- **GPS.** A photo without GPS borrows the position of the nearest photo with
  EXIF GPS within `gps_window_minutes`, when both times are trustworthy (EXIF,
  shifted EXIF, or a file name with a time of day). If photos on both sides
  qualify and are more than 2 km apart, nothing is borrowed. Borrowed
  positions (`gps_source = "inferred"`) are never donors.
- Emits `MetadataRepair` for each image whose values changed or do not come
  straight from EXIF, then the suggestions, then `RepairComplete`.
- Sessions scanned before schema version 2 have no camera recorded, so they
  yield no offset suggestions until rescanned.

### Commit

Preconditions: active session; no pass running.

- Items travel with their related files. During `ScanFolder`, a `.mov` that
  shares its stem with a still in the same folder (a Live Photo clip) is not
  a separate item. At `Commit`, every kept item is copied together with
  same-directory siblings that share its stem and have a RAW (`cr2`, `cr3`,
  `nef`, `arw`, `dng`, `orf`, `rw2`, `raf`, `srw`, `pef`), `heic`/`heif`,
  `mov`, or sidecar (`xmp`, `aae`, `dop`, `pp3`) extension, or that are named
  `<file name>.<ext>` (`IMG_1.jpg.xmp`). A decision on the item therefore
  covers the group. Companions take the item's final name, including any `-<n>`
  suffix, and are counted in `companions`, not `copied`.

- Creates `destination` (and any missing parents) if absent.
- Copies each `keep_id`'s file into `destination`. By default the path
  relative to the session folder is preserved (subdirectories included).
  When `folder_for_id` maps the id to a sub-path, the file instead lands
  at `destination/<sub-path>/<original filename>` (the trip/leg folder
  layout). Sub-paths are sanitised: an absolute path or one containing a
  `..` component is ignored and the file falls back to the preserved
  layout.
- Collision policy: if the destination file already exists — same size:
  treated as already copied (counts toward `copied`, making re-commits
  idempotent). Different size in the preserved layout: not overwritten,
  counted in `skipped`, reported in `errors` as `"<id>: name conflict"`.
  Different size in the `folder_for_id` layout: written under a `-<n>`
  suffix, since two distinct files legitimately share a name in one trip
  folder.
- Merge into an existing library (`merge_existing`): before copying, the
  back end indexes the destination by file size. An item whose bytes are
  identical to a file anywhere under the destination is not copied and is
  counted in `already_present`. Components of a `folder_for_id` sub-path
  reuse an existing destination folder that differs only in letter case.
  The check runs after the same-path, same-size check above.
- Free space: `Commit` fails with `FAILED_PRECONDITION` before copying when
  the bytes still to write exceed the space available at the destination
  (or its nearest existing ancestor). `EstimateCommit` returns the same
  figures without writing: `new_bytes` excludes items already present, and
  `fits` is true when the free space cannot be read.
- Copy failures (permissions, disk full, source disappeared) are
  reported per-file in `errors` and do not abort the run.
- Emits `CommitProgress` per file, then `CommitComplete`.
- Never modifies, moves, or deletes anything in the session folder.

### TrashImages

Preconditions: active session; no pass running (a pass cannot start while it
runs).

- The one call that changes the session folder. Each photo moves to the
  system Trash (`NSFileManager trashItemAtURL` on macOS; the shell's
  `IFileOperation` with the Recycle Bin on Windows), followed by its related
  files, the same set that `Commit` copies with it. Other systems report
  every photo as a failure.
- Nothing is deleted outright. A volume without a Trash refuses the move and
  the file stays; on Windows a delete that the shell would not recycle is
  aborted.
- A photo whose own file did not move is reported in `failures` and stays in
  the session. A photo that moved is in `trashed_ids` even when one of its
  related files stayed; that file is reported in `failures` as
  `"<file name>: <reason>"`.
- Moved photos leave the session: their rows, pass results and decisions are
  removed, so a resume no longer lists them, and their working images are
  deleted from the cache. The session's `trashed_count` grows by their number.
- `engine::set_trash_function` replaces the move for tests.

## 6. Code Generation

- **C++ (back end and GUI):** `protoc` generates the message classes, run by a CMake custom
  command wired in `proto/CMakeLists.txt`. The engine and the GUI link the same generated library,
  `kustavi::proto`.
- The proto file is the contract: any change must be accompanied by
  updates to `spec/proto.md`. The build regenerates the code.
- Field numbers are stable for the lifetime of the project; if a field
  is ever removed, its number must be `reserved`.

## 7. Versioning

The GUI and back end are one program; there is no cross-version compatibility requirement.
`GetInfoResponse.version` exists for diagnostics.
