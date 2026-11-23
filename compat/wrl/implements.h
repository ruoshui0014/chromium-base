// Minimal <wrl/implements.h> for MinGW-w64.
//
// mingw-w64 ships <wrl/client.h> (ComPtr) but not the WRL runtime-class helpers,
// while //base uses them for its small COM/WinRT server implementations
// (base/win/{enum_variant,com_init_balancer,dispatch_stub,async_operation,
// map,vector,reference}.h).  This file provides the subset those files need:
//
//   Microsoft::WRL::{ClassicCom, WinRt, WinRtClassicComMix,
//                    InhibitRoOriginateError, RuntimeClassFlags, RuntimeClass,
//                    Implements, FtmBase, Make}
//
// The contract matches the real WRL: one reference count, a QueryInterface that
// walks the declared interfaces, and the IInspectable methods for WinRT
// classes.  Aggregation and free-threaded marshaling are not implemented (not
// used by //base); FtmBase exists only so the code that names it compiles.

#ifndef COMPAT_WRL_IMPLEMENTS_H_
#define COMPAT_WRL_IMPLEMENTS_H_

#include <wrl/client.h>  // mingw-w64: Microsoft::WRL::ComPtr

#include <atomic>
#include <cstddef>
#include <inspectable.h>
#include <type_traits>
#include <unknwn.h>
#include <utility>

namespace Microsoft {
namespace WRL {

// Values match the Windows SDK's RuntimeClassType.
enum RuntimeClassType : unsigned int {
  WinRt = 0x1,
  ClassicCom = 0x2,
  WinRtClassicComMix = WinRt | ClassicCom,
  InhibitRoOriginateError = 0x4,
  InhibitFtmBase = 0x8,
};

template <unsigned int flags>
struct RuntimeClassFlags {
  static constexpr unsigned int value = flags;
  static constexpr bool is_winrt = (flags & WinRt) == WinRt;
  static constexpr bool is_classic_com = (flags & ClassicCom) == ClassicCom;
};

// Marshaling helper.  //base only names it as an additional interface and never
// relies on free-threaded marshaling, so an empty base is enough.
class FtmBase {
 public:
  FtmBase() = default;
  virtual ~FtmBase() = default;
};

// IUnknown implementation shared by classic and WinRT runtime classes.  The
// virtuals are overridden by RuntimeClass, so every interface subobject's vtable
// dispatches to the single implementation.
class RuntimeClassBase : public IUnknown {
 public:
  RuntimeClassBase() = default;
  RuntimeClassBase(const RuntimeClassBase&) = delete;
  RuntimeClassBase& operator=(const RuntimeClassBase&) = delete;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override {
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_count_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG count = --ref_count_;
    if (count == 0) {
      delete this;
    }
    return count;
  }

 protected:
  virtual ~RuntimeClassBase() = default;

  std::atomic<ULONG> ref_count_{1};
};

// WinRT flavour: additionally implements IInspectable.
class RuntimeClassBaseWinRt : public RuntimeClassBase, public IInspectable {
 public:
  HRESULT STDMETHODCALLTYPE GetIids(ULONG* iid_count, IID** iids) override {
    *iid_count = 0;
    *iids = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING* class_name) override {
    *class_name = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel* trust_level) override {
    *trust_level = BaseTrust;
    return S_OK;
  }

 protected:
  virtual ~RuntimeClassBaseWinRt() = default;
};

template <typename Flags, typename... Interfaces>
class RuntimeClass;

template <unsigned int flags, typename... Interfaces>
class RuntimeClass<RuntimeClassFlags<flags>, Interfaces...>
    : public std::conditional_t<RuntimeClassFlags<flags>::is_winrt,
                                RuntimeClassBaseWinRt,
                                RuntimeClassBase>,
      public Interfaces... {
 public:
  RuntimeClass() = default;
  RuntimeClass(const RuntimeClass&) = delete;
  RuntimeClass& operator=(const RuntimeClass&) = delete;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
    if (!out) {
      return E_POINTER;
    }
    *out = nullptr;
    if (riid == __uuidof(IUnknown)) {
      *out = static_cast<IUnknown*>(static_cast<Base*>(this));
      AddRef();
      return S_OK;
    }
    if constexpr (RuntimeClassFlags<flags>::is_winrt) {
      if (riid == __uuidof(IInspectable)) {
        *out = static_cast<IInspectable*>(this);
        AddRef();
        return S_OK;
      }
    }
    return QueryImpl(riid, out, std::index_sequence_for<Interfaces...>{});
  }

  ULONG STDMETHODCALLTYPE AddRef() override { return Base::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return Base::Release(); }

 protected:
  virtual ~RuntimeClass() = default;

 private:
  using Base = std::conditional_t<RuntimeClassFlags<flags>::is_winrt,
                                  RuntimeClassBaseWinRt,
                                  RuntimeClassBase>;

  template <typename Interface>
  HRESULT QueryOne(REFIID riid, void** out) {
    if constexpr (std::is_base_of_v<IUnknown, Interface>) {
      if (riid == __uuidof(Interface)) {
        *out = static_cast<Interface*>(this);
        AddRef();
        return S_OK;
      }
    }
    return E_NOINTERFACE;
  }

  template <std::size_t... N>
  HRESULT QueryImpl(REFIID riid, void** out, std::index_sequence<N...>) {
    HRESULT result = E_NOINTERFACE;
    auto try_one = [&](auto* typed) {
      using Interface = std::remove_pointer_t<decltype(typed)>;
      if (result != S_OK) {
        result = QueryOne<Interface>(riid, out);
      }
    };
    (try_one(static_cast<Interfaces*>(this)), ...);
    return result;
  }
};

// WRL's Implements<...> is an interface pack; //base only names it in
// post_async_results.h (not compiled here), so approximating it with a classic
// runtime class keeps the declaration valid.
template <typename... Interfaces>
using Implements = RuntimeClass<RuntimeClassFlags<ClassicCom>, Interfaces...>;

// Creates a COM object as a ComPtr.  The reference count starts at one and is
// moved into the returned ComPtr (no additional AddRef).
template <typename T, typename... Args>
ComPtr<T> Make(Args&&... args) {
  ComPtr<T> object;
  object.Attach(new T(std::forward<Args>(args)...));
  return object;
}

namespace Details {
// //base creates some objects through Microsoft::WRL::Details::Make.
template <typename T, typename... Args>
ComPtr<T> Make(Args&&... args) {
  return WRL::Make<T>(std::forward<Args>(args)...);
}
}  // namespace Details

}  // namespace WRL
}  // namespace Microsoft

#endif  // COMPAT_WRL_IMPLEMENTS_H_
