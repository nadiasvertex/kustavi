---
title: "Moving marked photos to the Trash is the only way the app touches originals, and it never deletes outright"
author: Christopher
date: 2026-12-05
branch: main
id: l-95a54a87
scope: repo
status: active
src: agent
touches:
  - AGENTS.md
  - backend/CMakeLists.txt
  - backend/include/engine.h
  - backend/include/store/store.h
  - backend/src/service/session_resume.cpp
  - backend/src/store/store.cpp
  - backend/test/engine_test.cpp
  - gui/app/commit_screens.cpp
  - gui/app/preview.cpp
  - gui/app/review_screen.cpp
---

## Decided
- A tester asked to delete unwanted photos right after a pass. The app stays non-destructive at commit, and a pass review offers "Move marked to Trash…" with a confirmation. Files go to the system Trash (Recycle Bin on Windows), never deleted outright, so a wrong mark can be undone from the Trash.
- A volume without a Trash refuses the move and the file stays. On Windows the shell would silently delete permanently on such drives, so a progress sink aborts any delete that the shell would not recycle.
- Trashed photos leave the session (rows removed, cascading to flags and decisions), and a running count is kept so the final screen does not claim the originals were untouched.

## Watch out
- Tests must not use the real Trash: give the engine a stand-in with set_trash_function.
- The Windows path was written without a Windows build to try it on; check it before a release.

In the code: backend/src/pass/trash.cpp (Windows), backend/src/pass/trash_apple.mm, backend/src/service/trash_pass.cpp, wizard_controller::trash_marked / forget_images, wizard_shell::confirm_trash.
