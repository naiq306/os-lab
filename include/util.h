#ifndef offsetof
  #ifdef __GNUC__
    #define offsetof(TYPE, MEMBER) __builtin_offsetof(TYPE, MEMBER)
  #else
    #define offsetof(TYPE, MEMBER) ((size_t)&(((TYPE *)0)->MEMBER))
  #endif
#endif

#ifndef container_of
  #ifdef __GNUC__
    #define container_of(ptr, type, member) ({                        \
        const __typeof__(((type *)0)->member) *__mptr = (ptr);        \
        (type *)((char *)__mptr - offsetof(type, member));            \
    })
  #else
    #define container_of(ptr, type, member)                           \
        ((type *)((char *)(ptr) - offsetof(type, member)))
  #endif
#endif