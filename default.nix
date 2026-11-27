{
  gcc16Stdenv,
  cmake,
  ninja,
  kdePackages,
  qt6,
  boost,
}:
# GCC 16+ builds everything: the C++20 modules and the C++26 static reflection in
# src/modules/books.cpp. Qt header workarounds live in
# src/cmake/GccQtModulesWorkaround.cmake.
gcc16Stdenv.mkDerivation {
  name = "biblerunner";
  version = "1.0.0";

  src = ./src;

  nativeBuildInputs = [
    cmake
    ninja
    kdePackages.extra-cmake-modules
    qt6.wrapQtAppsHook
  ];

  buildInputs = [
    kdePackages.kcoreaddons
    kdePackages.ki18n
    kdePackages.kconfig
    kdePackages.krunner
    kdePackages.kio
    kdePackages.knotifications
    # kcm_biblerunner (KCModule / KPasswordLineEdit)
    kdePackages.kcmutils
    kdePackages.kwidgetsaddons
    qt6.qtbase
    # headers (dev) + shared lib (out) for the Boost.Test tests
    boost
  ];

  # run the unit tests (built only with BUILD_TESTING=ON, see
  # src/CMakeLists.txt); the cmake hook already sets CTEST_OUTPUT_ON_FAILURE=1
  doCheck = true;
  checkPhase = "ctest";

  cmakeFlags = ["-GNinja" "-DBUILD_TESTING=ON"]; # C++20 modules need Ninja
}
