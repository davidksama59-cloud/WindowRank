#pragma once
#include <cstdlib>
#include <cstddef>
#include <limits>

#ifndef _LIBCPP_VERSION
// Older libstdc++ strings require the legacy allocator interface.
using std::wstring;
using std::vector;
using std::map;
#else
// Keep standard container semantics, using the system CRT for their storage.
// This no-exceptions build cannot continue on allocation failure.
template<class T> struct CrtStorage {
    using value_type=T;
    CrtStorage() noexcept=default;
    template<class U> CrtStorage(const CrtStorage<U>&) noexcept {}
    T* allocate(size_t n){
        static_assert(alignof(T)<=alignof(std::max_align_t),"over-aligned element");
        if(n>std::numeric_limits<size_t>::max()/sizeof(T))std::abort();
        void* p=std::malloc(n?n*sizeof(T):1);
        if(!p)std::abort();
        return static_cast<T*>(p);
    }
    void deallocate(T* p,size_t) noexcept {std::free(p);}
};
template<class T,class U> bool operator==(CrtStorage<T>,CrtStorage<U>){return true;}
template<class T,class U> bool operator!=(CrtStorage<T>,CrtStorage<U>){return false;}
using wstring=std::basic_string<wchar_t,std::char_traits<wchar_t>,CrtStorage<wchar_t>>;
template<class T> using vector=std::vector<T,CrtStorage<T>>;
template<class K,class V,class Compare=std::less<K>>
using map=std::map<K,V,Compare,CrtStorage<std::pair<const K,V>>>;
#endif
