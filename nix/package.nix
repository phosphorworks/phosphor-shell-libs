# SPDX-FileCopyrightText: 2026 Phosphor Works Team
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# The phosphor-shell-libs package: every shell library, its headers and its
# CMake package files. It links the phosphor-libs commit that
# cmake/PhosphorShellLibsDependencies.cmake pins, which nix/phosphor-libs.nix
# builds as a derivation of its own (passthru.phosphorLibs), and propagates it,
# so that a consumer of the CMake packages finds the libraries that they need.
# The package builds and runs the test suite in the sandbox, and the flake's
# `checks.<system>.tests` is the same derivation. `withTests = false` builds it
# with no tests.
#
# passthru.dependencies holds every derivation that the package builds from
# pinned sources: phosphor-libs, phosphor-components and the archives. The Nix
# job of the shared CI caches it, so a run that changes only this repository
# builds only its libraries.
{
  lib,
  stdenv,
  callPackage,
  fetchurl,
  linkFarm,
  cmake,
  ninja,
  pkg-config,
  qt6,
  kdePackages,
  wayland,
  wayland-scanner,
  libxkbcommon,
  vulkan-headers,
  dbus,
  pipewire,
  pam,
  ddcutil,
  python3,
  glib,
  gobject-introspection,
  makeFontsConf,
  dejavu_fonts,
  src,
  version,
  withTests ? true,
}:

let
  # The pinned phosphor-libs commit (cmake/PhosphorShellLibsDependencies.cmake)
  # and the Luau and jsoncons archives that commit pins in its
  # cmake/PhosphorDependencies.cmake, with the test data of this tree (the
  # surface packs) when the tests are built. The sandbox has no network, so
  # they are fetched here as fixed-output derivations and handed to CMake as
  # one directory (PHOSPHOR_DEPS_ARCHIVES), each under the FILE name its pin
  # gives it. CMake checks each against the pin's hash again before unpacking
  # it. fetchurl, not fetchFromGitHub: the pin hashes the archive file itself.
  phosphorLibsArchive = {
    name = "phosphor-libs-d62738df59e285dd6c5efc84fbb8213d47791ec7.tar.gz";
    path = fetchurl {
      url = "https://github.com/phosphorworks/phosphor-libs/archive/d62738df59e285dd6c5efc84fbb8213d47791ec7.tar.gz";
      # sha256 98efb299f8844429a95a9ee4dbade8be423b1cfa4368d0ab82828ee7a70214f8
      hash = "sha256-mO+ymfiERCmpWp7k263ovkI7HPpDaNCrgoKO56cCFPg=";
    };
  };
  phosphorComponentsArchive = {
    name = "phosphor-components-ddc2011873a29696b715598c4d142db740f2c1a8.tar.gz";
    path = fetchurl {
      url = "https://github.com/phosphorworks/phosphor-components/archive/ddc2011873a29696b715598c4d142db740f2c1a8.tar.gz";
      # sha256 802e032660dcf50c19974491f4f8bb4a979a5367e35e94f43dd773795b52a5ab
      hash = "sha256-gC4DJmDc9QwZl0SR9Pi7SpeaU2fjXpT0PddzeVtSpas=";
    };
  };
  # The Luau and jsoncons archives of the pinned phosphor-libs commit, which
  # the phosphor-libs derivation builds.
  phosphorLibsArchives = linkFarm "phosphor-libs-deps-archives" [
    {
      name = "luau-0.745.tar.gz";
      path = fetchurl {
        url = "https://github.com/luau-lang/luau/archive/refs/tags/0.745.tar.gz";
        # sha256 53c22773bace6cabbabaead576fbc08d11a0317fce11a3dbf9d027dda6849248
        hash = "sha256-U8Inc7rObKu6uurVdvvAjRGgMX/OEaPb+dAn3aaEkkg=";
      };
    }
    {
      name = "jsoncons-1.10.0.tar.gz";
      path = fetchurl {
        url = "https://github.com/danielaparker/jsoncons/archive/refs/tags/v1.10.0.tar.gz";
        # sha256 c829350a2eece662beb378143e2ab1c1cbb07d703687bf168626665a8a7d8bc1
        hash = "sha256-yCk1Ci7s5mK+s3gUPiqxwcuwfXA2h78WhiZmWop9i8E=";
      };
    }
  ];
  # The phosphor-libs archive, whose CMake modules (the test helpers) this
  # tree reads, and the shader packs of the tests.
  depsArchives = linkFarm "phosphor-shell-libs-deps-archives" (
    [ phosphorLibsArchive ]
    ++ lib.optionals withTests [
      {
        name = "phosphor-shader-packs-8ce88532654a861aec5a7d34e90a7151cad6fffa.tar.gz";
        path = fetchurl {
          url = "https://github.com/phosphorworks/phosphor-shader-packs/archive/8ce88532654a861aec5a7d34e90a7151cad6fffa.tar.gz";
          # sha256 5038409bd91e5edef5d0c148e29d6d9764c4a636d69b039267bd27dd9939e48f
          hash = "sha256-UDhAm9keXt710MFI4p1tl2TEpjbWmwOSZ70n3Zk55I8=";
        };
      }
    ]
  );

  # phosphor-libs at the pinned commit, with the optional parts that the tree
  # built here: KGlobalAccel (phosphor-shortcuts).
  phosphorLibs = callPackage ./phosphor-libs.nix {
    src = phosphorLibsArchive.path;
    # The pinned commit.
    version = lib.removeSuffix ".tar.gz" (lib.removePrefix "phosphor-libs-" phosphorLibsArchive.name);
    archives = phosphorLibsArchives;
  };
  phosphorComponents = callPackage ./phosphor-components.nix {
    src = phosphorComponentsArchive.path;
    version = lib.removeSuffix ".tar.gz" (
      lib.removePrefix "phosphor-components-" phosphorComponentsArchive.name
    );
    archives = linkFarm "phosphor-components-deps-archives" [ phosphorLibsArchive ];
    inherit phosphorLibs;
  };
  trayFixturePython = python3.withPackages (ps: [
    ps.dbus-python
    ps.pygobject3
  ]);
in
stdenv.mkDerivation {
  pname = "phosphor-shell-libs";
  inherit version src;

  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    kdePackages.extra-cmake-modules
    wayland-scanner
    # Its environment hook collects every Qt input's plugin and QML directories
    # (QtQuick, Controls, Kirigami, each in its own store path) into
    # qtWrapperArgs, which preCheck turns into the test environment.
    qt6.wrapQtAppsHook
  ];

  # Libraries and their QML modules, no applications to wrap.
  dontWrapQtApps = true;

  buildInputs = [
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtshadertools
    qt6.qtsvg
    qt6.qtwayland
    wayland
    # Qt declares QVulkanInstance only with the Vulkan headers present, and
    # phosphor-surfaces uses it when Qt has Vulkan, as nixpkgs' Qt does.
    vulkan-headers
    # The shell libraries draw their icons through Kirigami.
    kdePackages.kirigami
    # phosphor-shell-lock reads the keyboard layout and Caps Lock from the
    # seat's keymap.
    libxkbcommon
    # The service libraries' system interfaces: PipeWire, polkit-qt6, PAM, and
    # ddcutil for phosphor-service-brightness's optional external-monitor
    # backend.
    pipewire
    kdePackages.polkit-qt-1
    pam
    ddcutil
  ];

  # The CMake packages of the shell libraries find those of phosphor-libs and
  # phosphor-components.
  propagatedBuildInputs = [
    phosphorLibs
    phosphorComponents
  ];

  # dbus-run-session gives each test a private session bus
  # (cmake/PhosphorTestIsolation.cmake). The tray tests run a fixture of real
  # StatusNotifierItem apps (libs/phosphor-shell-bar/tests/tray-fixture.py)
  # through a Python with dbus-python and PyGObject, which reaches GLib
  # through gobject-introspection.
  nativeCheckInputs = [
    dbus
    trayFixturePython
    gobject-introspection
  ];
  checkInputs = [ glib ];

  cmakeFlags = [
    "-DCMAKE_BUILD_TYPE=Release"
    "-DBUILD_TESTING=${if withTests then "ON" else "OFF"}"
    "-DPHOSPHOR_DEPS_ARCHIVES=${depsArchives}"
    "-DPHOSPHOR_LIBS_INSTALLED=ON"
    "-DPHOSPHOR_COMPONENTS_INSTALLED=ON"
    "-DKDE_INSTALL_QTPLUGINDIR=${placeholder "out"}/${qt6.qtbase.qtPluginPrefix}"
    "-DKDE_INSTALL_QMLDIR=${placeholder "out"}/${qt6.qtbase.qtQmlPrefix}"
  ]
  # The interpreter the tray tests launch their fixture with, named so CMake
  # cannot pick another Python on PATH that lacks the modules.
  ++ lib.optional withTests "-DPython3_EXECUTABLE=${trayFixturePython.interpreter}";

  doCheck = withTests;
  # The tests run uninstalled, from the build tree, so nothing wraps them.
  # nixpkgs' Qt finds QML modules through NIXPKGS_QT6_QML_IMPORT_PATH and
  # plugins through QT_PLUGIN_PATH, and wrapQtAppsHook puts both only into the
  # wrapper arguments of installed programs. Export the same entries here, so
  # the tests that load QtQuick, Controls or Kirigami find them. Then the
  # offscreen platform for the GUI tests, and a writable HOME for the ones the
  # XDG sandbox does not cover.
  preCheck = ''
    for ((i = 0; i + 3 < ''${#qtWrapperArgs[@]}; i++)); do
      if [[ "''${qtWrapperArgs[i]}" == --prefix ]]; then
        case "''${qtWrapperArgs[i + 1]}" in
          NIXPKGS_QT6_QML_IMPORT_PATH | QT_PLUGIN_PATH)
            addToSearchPath "''${qtWrapperArgs[i + 1]}" "''${qtWrapperArgs[i + 3]}"
            ;;
        esac
      fi
    done
    export NIXPKGS_QT6_QML_IMPORT_PATH QT_PLUGIN_PATH
    # GLib's typelibs, for the tray fixture's `from gi.repository import GLib`.
    addToSearchPath GI_TYPELIB_PATH "${glib.out}/lib/girepository-1.0"
    export GI_TYPELIB_PATH
    # One real font family, so the theme's font tests resolve an installed face.
    export FONTCONFIG_FILE=${makeFontsConf { fontDirectories = [ dejavu_fonts ]; }}
    export QT_QPA_PLATFORM=offscreen
    export HOME="$(mktemp -d)"
    export CTEST_OUTPUT_ON_FAILURE=1
  '';

  passthru = {
    inherit phosphorLibs phosphorComponents;
    dependencies = linkFarm "phosphor-shell-libs-dependencies" [
      {
        name = "phosphor-libs";
        path = phosphorLibs;
      }
      {
        name = "phosphor-components";
        path = phosphorComponents;
      }
      {
        name = "archives";
        path = depsArchives;
      }
    ];
  };

  meta = {
    description = "LGPL Qt 6 libraries for building a Wayland desktop shell";
    homepage = "https://github.com/phosphorworks/phosphor-shell-libs";
    license = with lib.licenses; [
      lgpl21Plus
      mit
      boost
      # The vendored wlr-gamma-control protocol of phosphor-service-nightlight.
      hpndSellVariant
      # The generated Unicode CLDR emoji data in libs/phosphor-shell-launcher/src/emojidata_p.cpp.
      unicode-30
    ];
    platforms = [
      "x86_64-linux"
      "aarch64-linux"
    ];
  };
}
