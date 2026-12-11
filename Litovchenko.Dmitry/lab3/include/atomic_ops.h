#pragma once

template <class T>
inline T load_acq(const T* p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }

template <class T>
inline void store_rel(T* p, T v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }

template <class T>
inline T fetch_add(T* p, T v) { return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }

inline void cpu_relax() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#else
    __asm__ volatile("" ::: "memory");
#endif
}
