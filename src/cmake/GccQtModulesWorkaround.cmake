# GCC 16 cannot build/import C++20 modules that include some Qt headers.
# This writes patched copies of those headers into the build directory and puts
# it first on the include path. The installed Qt is not modified, and the edits
# only affect compile-time properties (linkage and type names), not layouts.
#
# Configuration fails if an expected line is gone (e.g. after a Qt update);
# check then whether the corresponding workaround is still needed.

get_target_property(_qt_core_hints Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
find_path(QT_CORE_HEADER_DIR NAMES qtypeinfo.h
          HINTS ${_qt_core_hints} PATH_SUFFIXES QtCore
          NO_DEFAULT_PATH REQUIRED)

set(QT_SHIM_DIR "${CMAKE_CURRENT_BINARY_DIR}/qt-gcc-shim")

# replace `old` with `new` in the variable `content`, failing if absent
function(qt_shim_replace old new)
    string(FIND "${content}" "${old}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Qt GCC workaround: '${old}' not found in ${header}")
    endif()
    string(REPLACE "${old}" "${new}" content "${content}")
    set(content "${content}" PARENT_SCOPE)
endfunction()

macro(qt_shim_begin name)
    set(header "${name}")
    file(READ "${QT_CORE_HEADER_DIR}/${header}" content)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${QT_CORE_HEADER_DIR}/${header}")
endmacro()

# only touches the output when it changes, so reconfiguring doesn't rebuild all
macro(qt_shim_end)
    file(WRITE "${QT_SHIM_DIR}/${header}.tmp" "${content}")
    configure_file("${QT_SHIM_DIR}/${header}.tmp"
                   "${QT_SHIM_DIR}/QtCore/${header}" COPYONLY)
endmacro()

# 1. `static` gives the function internal linkage, so the lambda inside it is a
#    TU-local entity exposed by the module (hard error)
qt_shim_begin(qbytearrayalgorithms.h)
qt_shim_replace("static inline T toIntegral(" "inline T toIntegral(")
qt_shim_end()

# 2. same problem, here with a local constant used as a template argument
qt_shim_begin(qobjectdefs_impl.h)
qt_shim_replace(
    "static constexpr std::enable_if_t<QtPrivate::countMatchingArguments"
    "constexpr std::enable_if_t<QtPrivate::countMatchingArguments")
qt_shim_end()

# 3. GCC fails to merge unnamed structs coming from several modules. The header
#    has one such object in Qt 6.11 and two in 6.12, so give each its own name
qt_shim_begin(qcomparehelpers.h)
set(_unnamed "inline constexpr struct { /* Niebloid */")
string(LENGTH "${_unnamed}" _unnamed_length)
set(_index 0)
string(FIND "${content}" "${_unnamed}" _position)
while(NOT _position EQUAL -1)
    math(EXPR _index "${_index} + 1")
    # string(REPLACE) would replace every match, so splice this one only
    string(SUBSTRING "${content}" 0 ${_position} _head)
    math(EXPR _rest "${_position} + ${_unnamed_length}")
    string(SUBSTRING "${content}" ${_rest} -1 _tail)
    set(content "${_head}inline constexpr struct QtNiebloid${_index} { /* Niebloid */${_tail}")
    string(FIND "${content}" "${_unnamed}" _position)
endwhile()
if(_index EQUAL 0)
    message(FATAL_ERROR "Qt GCC workaround: '${_unnamed}' not found in ${header}")
endif()
qt_shim_end()

# 4. same for the unnamed enum in every QTypeInfo specialization; naming it is
#    not enough, so use static constexpr members instead
qt_shim_begin(qtypeinfo.h)
qt_shim_replace([=[    enum { \
        isComplex = ]=] [=[    static constexpr bool isComplex = ]=])
qt_shim_replace([=[QtPrivate::qIsComplex<TYPE>, \
        isRelocatable = ]=] [=[QtPrivate::qIsComplex<TYPE>; \
    static constexpr bool isRelocatable = ]=])
qt_shim_replace([=[QtPrivate::qIsRelocatable<TYPE>, \
        isPointer ]=] [=[QtPrivate::qIsRelocatable<TYPE>; \
    static constexpr bool isPointer ]=])
qt_shim_replace([=[std::is_pointer_v< TYPE >, \
        isIntegral ]=] [=[std::is_pointer_v< TYPE >; \
    static constexpr bool isIntegral ]=])
qt_shim_replace([=[std::is_integral< TYPE >::value, \
        isValueInitializationBitwiseZero = ]=] [=[std::is_integral< TYPE >::value; \
    static constexpr bool isValueInitializationBitwiseZero = ]=])
qt_shim_replace([=[QtPrivate::qIsValueInitializationBitwiseZero<TYPE>, \
    }; \
]=] [=[QtPrivate::qIsValueInitializationBitwiseZero<TYPE>; \
]=])
qt_shim_end()

# 5. as 1; this one is only exposed in optimized builds (Release)
qt_shim_begin(qbytearrayview.h)
qt_shim_replace("static constexpr qsizetype lengthHelperPointer("
                "constexpr qsizetype lengthHelperPointer(")
qt_shim_end()

# 6. Qt 6.12 added a tag type in an anonymous namespace, which is TU-local
if(Qt6Core_VERSION VERSION_GREATER_EQUAL 6.12)
    qt_shim_begin(qobject_impl.h)
    qt_shim_replace("namespace { struct UniqueType; }" "struct UniqueType;")
    qt_shim_end()
endif()

include_directories(BEFORE "${QT_SHIM_DIR}")
