#include "pass/trash.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shobjidl.h>
#endif

namespace kustavi {

#if defined(_WIN32)

namespace {

// Refuses every delete that the shell would not recycle, so a volume without
// a Recycle Bin fails the operation instead of losing the file.
class recycle_only_sink final : public IFileOperationProgressSink {
public:
  auto STDMETHODCALLTYPE QueryInterface(REFIID riid, void **object)
      -> HRESULT override {
    if (riid == IID_IUnknown || riid == IID_IFileOperationProgressSink) {
      *object = static_cast<IFileOperationProgressSink *>(this);
      AddRef();
      return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
  }
  auto STDMETHODCALLTYPE AddRef() -> ULONG override { return ++refs_; }
  auto STDMETHODCALLTYPE Release() -> ULONG override { return --refs_; }

  auto STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem * /*item*/)
      -> HRESULT override {
    if ((flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) == 0) {
      refused = true;
      return E_ABORT;
    }
    return S_OK;
  }

  auto STDMETHODCALLTYPE StartOperations() -> HRESULT override { return S_OK; }
  auto STDMETHODCALLTYPE FinishOperations(HRESULT) -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem *, LPCWSTR)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT,
                                        IShellItem *) -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem *, IShellItem *,
                                      LPCWSTR, HRESULT, IShellItem *)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem *, IShellItem *,
                                      LPCWSTR, HRESULT, IShellItem *)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem *, HRESULT,
                                        IShellItem *) -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem *, LPCWSTR)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR,
                                     DWORD, HRESULT, IShellItem *)
      -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE UpdateProgress(UINT, UINT) -> HRESULT override {
    return S_OK;
  }
  auto STDMETHODCALLTYPE ResetTimer() -> HRESULT override { return S_OK; }
  auto STDMETHODCALLTYPE PauseTimer() -> HRESULT override { return S_OK; }
  auto STDMETHODCALLTYPE ResumeTimer() -> HRESULT override { return S_OK; }

  bool refused = false;

private:
  ULONG refs_ = 1;
};

template <class T> struct com_ptr {
  T *p = nullptr;
  com_ptr() = default;
  com_ptr(const com_ptr &) = delete;
  auto operator=(const com_ptr &) -> com_ptr & = delete;
  ~com_ptr() {
    if (p != nullptr) {
      p->Release();
    }
  }
};

} // namespace

auto move_to_trash(const std::filesystem::path &path)
    -> std::optional<std::string> {
  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED |
                                                   COINIT_DISABLE_OLE1DDE);
  const bool uninit = SUCCEEDED(init);
  struct com_scope {
    bool active;
    ~com_scope() {
      if (active) {
        CoUninitialize();
      }
    }
  } scope{uninit};

  com_ptr<IFileOperation> operation;
  if (FAILED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(&operation.p)))) {
    return "the Recycle Bin is not available";
  }
  if (FAILED(operation.p->SetOperationFlags(
          FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT |
          FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE))) {
    return "the Recycle Bin is not available";
  }
  com_ptr<IShellItem> item;
  if (FAILED(SHCreateItemFromParsingName(path.wstring().c_str(), nullptr,
                                         IID_PPV_ARGS(&item.p)))) {
    return "file not found";
  }
  recycle_only_sink sink;
  DWORD cookie = 0;
  if (FAILED(operation.p->Advise(&sink, &cookie))) {
    return "the Recycle Bin is not available";
  }
  const HRESULT queued = operation.p->DeleteItem(item.p, nullptr);
  const HRESULT done =
      SUCCEEDED(queued) ? operation.p->PerformOperations() : queued;
  BOOL aborted = FALSE;
  operation.p->GetAnyOperationsAborted(&aborted);
  operation.p->Unadvise(cookie);
  if (sink.refused) {
    return "this drive has no Recycle Bin";
  }
  if (FAILED(done) || aborted != FALSE) {
    return "Windows did not move the file to the Recycle Bin";
  }
  return std::nullopt;
}

#elif !defined(__APPLE__)

auto move_to_trash(const std::filesystem::path & /*path*/)
    -> std::optional<std::string> {
  return "moving files to the Trash is not supported on this system";
}

#endif

} // namespace kustavi
