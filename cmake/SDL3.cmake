# SDL3, for the window and input. The system's copy is used if there is one;
# otherwise the source is downloaded and built with Spode as a static library.
find_package(SDL3 3.2 CONFIG QUIET)
if(NOT SDL3_FOUND)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  if(UNIX AND NOT APPLE)
    # SDL stops the build on Linux if the X11 or Wayland headers, or the header of
    # any X11 extension it can use, are missing. A machine that only builds and
    # tests may lack them, so build without whatever is not there.
    find_package(X11 QUIET)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(SPODE_WAYLAND QUIET wayland-client)
    endif()
    if(X11_FOUND AND X11_Xext_FOUND)
      foreach(extension XCURSOR=Xcursor/Xcursor.h XDBE=extensions/Xdbe.h XINPUT=extensions/XInput2.h
                        XFIXES=extensions/Xfixes.h XRANDR=extensions/Xrandr.h XSCRNSAVER=extensions/scrnsaver.h
                        XSHAPE=extensions/shape.h XSYNC=extensions/sync.h XTEST=extensions/XTest.h)
        string(REPLACE "=" ";" extension ${extension})
        list(GET extension 0 name)
        list(GET extension 1 header)
        find_path(SPODE_X11_${name}_INCLUDE X11/${header})
        if(NOT SPODE_X11_${name}_INCLUDE)
          message(STATUS "X11/${header} not found: building SDL without it")
          set(SDL_X11_${name} OFF CACHE BOOL "" FORCE)
        endif()
      endforeach()
    elseif(NOT SPODE_WAYLAND_FOUND)
      message(WARNING "No X11 or Wayland development files: spode will build but cannot open a window")
      set(SDL_UNIX_CONSOLE_BUILD ON CACHE BOOL "" FORCE)
    endif()
  endif()
  FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
    URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(SDL3)
endif()
