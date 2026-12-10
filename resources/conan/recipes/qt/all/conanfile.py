import glob
import json
import os
import re
import shutil
import subprocess
import sys

from conan import ConanFile
from conan.errors import ConanException, ConanInvalidConfiguration
from conan.tools.files import save

required_conan_version = ">=2.0"

_QT_INFO_FILE = "qt_info.json"
_QT_INFO_QUERY_KEYS = {
    "prefix": "QT_INSTALL_PREFIX",
    "headers": "QT_INSTALL_HEADERS",
    "libs": "QT_INSTALL_LIBS",
    "bins": "QT_INSTALL_BINS",
    "libexecs": "QT_INSTALL_LIBEXECS",
    "plugins": "QT_INSTALL_PLUGINS",
    "qml": "QT_INSTALL_QML",
}

_NON_MODULE_CMAKE_DIRS = re.compile(r"^Qt6(BuildInternals|HostInfo|.*Tools|.*Plugin|.*Plugins)$")

def _query_qt(tool):
    """Run 'qtpaths --query' / 'qmake -query' and return the key/value map, or None."""
    name = os.path.basename(tool).lower()
    arg = "--query" if name.startswith("qtpaths") else "-query"

    try:
        out = subprocess.run([tool, arg], capture_output=True, text=True, timeout=60, check=True).stdout
    except (OSError, subprocess.SubprocessError):
        return None

    result = {}
    for line in out.splitlines():
        key, sep, value = line.partition(":")
        if sep:
            result[key.strip()] = value.strip()

    return result if result.get("QT_VERSION", "").startswith("6.") else None


def _tools_in(bindir):
    exe = ".exe" if sys.platform == "win32" else ""

    for name in ("qtpaths6", "qtpaths", "qmake6", "qmake"):
        candidate = os.path.join(bindir, name + exe)
        if os.path.isfile(candidate):
            yield candidate


def _default_search_roots():
    """Default paths for maintenance tool installations."""
    roots = [os.path.join(os.path.expanduser("~"), "Qt")]
    if sys.platform == "win32":
        roots.append("C:/Qt")

    return roots


def _version_tuple(version):
    return tuple(int(x) for x in re.findall(r"\d+", str(version))[:3])


def _installer_prefixes(roots, version=None):
    """Find maintance tool installed <root>/<version>/<arch> style versions, newest first."""
    found = []

    for root in roots:
        root = os.path.expanduser(root)
        for version_dir in glob.glob(os.path.join(root, str(version) if version else "6.*")):
            for prefix in sorted(glob.glob(os.path.join(version_dir, "*"))):
                if os.path.isdir(os.path.join(prefix, "bin")):
                    found.append((_version_tuple(os.path.basename(version_dir)), prefix))

    found.sort(key=lambda entry: entry[0], reverse=True)
    return [prefix for _, prefix in found]


def _candidate_tools(explicit_prefix=None, version=None, search_roots=None):
    """Yield qtpaths/qmake executables, most specific first."""
    prefixes = []

    if explicit_prefix:
        prefixes.append(explicit_prefix)
    else:
        for var in ("QT_ROOT_DIR", "Qt6_DIR", "QTDIR"):
            value = os.environ.get(var)
            if not value:
                continue
            # Accept both - <prefix> and <prefix>/lib/cmake/Qt6
            prefixes.append(value)
            prefixes.append(os.path.normpath(os.path.join(value, "..", "..", "..")))

    for prefix in prefixes:
        yield from _tools_in(os.path.join(prefix, "bin"))

    if explicit_prefix:
        return

    # Find tools provided by PATH
    for name in ("qtpaths6", "qtpaths", "qmake6", "qmake"):
        found = shutil.which(name)
        if found:
            yield found

    # Find tools provided by installations of the maintenance tool
    roots = _default_search_roots() if search_roots is None else search_roots
    for prefix in _installer_prefixes(roots, version):
        yield from _tools_in(os.path.join(prefix, "bin"))


def _is_distribution_qt(info):
    prefix = os.path.normpath(info.get("QT_INSTALL_PREFIX", ""))
    return prefix in ("/usr", "/usr/local") or prefix.startswith(("/usr/", "/opt/homebrew/"))


def _qt_modules(libs_dir):
    """Qt modules from <libs>/cmake/Qt6<Module>"""
    cmake_dir = os.path.join(libs_dir, "cmake")
    if not os.path.isdir(cmake_dir):
        return []

    return sorted(d[len("Qt6"):] for d in os.listdir(cmake_dir)
                  if d.startswith("Qt6") and d != "Qt6"
                  and not _NON_MODULE_CMAKE_DIRS.match(d)
                  and os.path.isfile(os.path.join(cmake_dir, d, f"{d}AdditionalTargetInfo.cmake")))


def _read_cmake_version(cmake_qt6_dir):
    """Qt version from <libs>/cmake/Qt6/Qt6ConfigVersion*.cmake, or None."""
    for name in ("Qt6ConfigVersionImpl.cmake", "Qt6ConfigVersion.cmake"):
        version_file = os.path.join(cmake_qt6_dir, name)

        if os.path.isfile(version_file):
            with open(version_file) as f:
                m = re.search(r'set\(PACKAGE_VERSION\s+"([^"]+)"\)', f.read())
            if m:
                return m.group(1)

    return None


def _detect_qt(explicit_prefix=None, version=None, accept=None, log=None, search_roots=None):
    """Return _QT_INFO_QUERY_KEYS for the first Qt with matching version and succeeding check against accept()."""
    seen = set()

    for tool in _candidate_tools(explicit_prefix, version, search_roots):
        real = os.path.realpath(tool)
        if real in seen:
            continue

        seen.add(real)
        info = _query_qt(tool)
        if not info or (version is not None and info["QT_VERSION"] != str(version)):
            continue

        reason = accept(info) if accept else None

        if reason:
            if log:
                log(f"Ignoring Qt {info['QT_VERSION']} in {info.get('QT_INSTALL_PREFIX')}: {reason}")
            continue

        return info

    return None


class QtConan(ConanFile):
    name = "qt"
    description = ("Qt fake package which makes an already installed, matching Qt a "
                   "versioned conan dependency")
    license = "LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only OR LicenseRef-Qt-Commercial"
    homepage = "https://www.qt.io"
    topics = ("qt", "ui", "framework", "system")
    package_type = "shared-library"
    settings = "os", "arch", "compiler", "build_type"

    package_id_non_embed_mode = "patch_mode"
    package_id_unknown_mode = "patch_mode"
    package_id_embed_mode = "patch_mode"

    # As this is a local fake package: build, but never upload it
    build_policy = "missing"
    upload_policy = "skip"

    @property
    def _msvc_abi(self):
        compiler = str(self.settings.compiler)
        return compiler == "msvc" or (compiler == "clang" and self.settings.get_safe("compiler.runtime"))

    def set_version(self):
        # Auto-detect version, if 'conan create' is called without '--version'
        if not self.version:
            info = _detect_qt()
            if not info:
                raise ConanException("No Qt 6 installation found to derive the version from, "
                                     "pass --version=<qt version>")
            self.version = info["QT_VERSION"]

    def package_id(self):
        # As Qt itself is installed outside this recipe, remove most of the package_id forming
        # attributes.
        del self.info.settings.build_type

        for sub in ("cppstd", "cstd", "libcxx", "runtime", "runtime_type", "runtime_version",
                    "update", "version"):
            self.info.settings.rm_safe(f"compiler.{sub}")

        if self.info.settings.os != "Windows":
            # Only on Windows the toolchain flavor (msvc/mingw/llvm-mingw) selects a different Qt
            del self.info.settings.compiler

    def validate(self):
        if not str(self.version).startswith("6."):
            raise ConanInvalidConfiguration("Only Qt 6.x is supported by this recipe")

    def _find_qt(self, quiet=False):
        prefix = self.conf.get("user.qt:prefix", check_type=str)

        return _detect_qt(prefix, self.version, accept=self._reject_reason,
                          log=None if quiet else self.output.warning,
                          search_roots=self.conf.get("user.qt:search_roots", check_type=list))

    def _reject_reason(self, info):
        xspec = info.get("QMAKE_XSPEC", "")

        if any(target in xspec for target in ("android", "wasm", "ios")):
            return f"built for target platform {xspec}"

        if self.settings.os != "Windows":
            return None

        if self._msvc_abi:
            ok = "msvc" in xspec
        elif self.settings.compiler == "clang":
            ok = "clang-g++" in xspec
        else:
            ok = "g++" in xspec and "clang" not in xspec

        if not ok:
            return f"built for {xspec}, profile uses {self.settings.compiler}"

        if ("arm64" in xspec) != (self.settings.arch == "armv8"):
            return f"built for {xspec}, profile arch is {self.settings.arch}"

        return None

    def package(self):
        info = self._find_qt()
        if not info:
            raise ConanException(
                f"Qt {self.version} not found. Use user.qt:prefix, QT_ROOT_DIR, Qt6_DIR, QTDIR, "
                "qtpaths/qmake in PATH or user.qt:search_roots to find it.")

        self.output.info(f"Using Qt {self.version} from {info['QT_INSTALL_PREFIX']}")

        # Save information to survive until the package_info stage
        paths = {k: os.path.normpath(info[v]).replace("\\", "/")
                 for k, v in _QT_INFO_QUERY_KEYS.items() if info.get(v)}
        modules = _qt_modules(info["QT_INSTALL_LIBS"])
        data = {
            "version": info["QT_VERSION"],
            "distribution": _is_distribution_qt(info),
            "paths": paths,
            "cmake_dir": os.path.join(paths["libs"], "cmake", "Qt6").replace("\\", "/"),
            "modules": modules,
        }
        save(self, os.path.join(self.package_folder, _QT_INFO_FILE), json.dumps(data, indent=2))
        self.output.info(f"Qt {data['version']}: {len(modules)} modules")

    def package_info(self):
        # Restore saved information from package stage
        with open(os.path.join(self.package_folder, _QT_INFO_FILE)) as f:
            info = json.load(f)

        paths = info["paths"]
        prefix = paths["prefix"]
        libs = paths["libs"]

        # Only use Qt's own CMake config files from CMAKE_PREFIX_PATH
        self.cpp_info.set_property("cmake_find_mode", "none")
        self.cpp_info.set_property("cmake_file_name", "Qt6")
        self.cpp_info.set_property("cmake_target_name", "Qt6::Core")
        self.cpp_info.builddirs = [prefix]
        self.cpp_info.includedirs = []
        self.cpp_info.libdirs = []
        self.cpp_info.bindirs = []
        self.cpp_info.resdirs = []
        self.cpp_info.frameworkdirs = []

        # Define modules as components
        for module in info["modules"]:
            comp = self.cpp_info.components[f"qt{module}"]
            comp.set_property("cmake_target_name", f"Qt6::{module}")
            comp.set_property("pkg_config_name", f"conan-qt6-{module.lower()}")
            comp.includedirs = []
            comp.libdirs = []
            comp.bindirs = []
            comp.resdirs = []
            comp.frameworkdirs = []

        self.buildenv_info.prepend_path("CMAKE_PREFIX_PATH", prefix)
        for key in ("bins", "libexecs"):
            if paths.get(key):
                self.buildenv_info.append_path("PATH", paths[key])

        if info["distribution"]:
            return

        self.buildenv_info.define_path("QT_ROOT_DIR", prefix)
        self.buildenv_info.prepend_path("PKG_CONFIG_PATH", os.path.join(libs, "pkgconfig"))

        # Runtime lookup of the Qt libraries
        for env in (self.buildenv_info, self.runenv_info):
            if self.settings.os == "Windows":
                env.prepend_path("PATH", paths["bins"])
            elif self.settings.os == "Macos":
                env.prepend_path("DYLD_FRAMEWORK_PATH", libs)
                env.prepend_path("DYLD_LIBRARY_PATH", libs)
            else:
                env.prepend_path("LD_LIBRARY_PATH", libs)
