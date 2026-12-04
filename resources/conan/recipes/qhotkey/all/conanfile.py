from conan import ConanFile
from conan.tools.cmake import CMakeToolchain, CMake, cmake_layout, CMakeDeps
from conan.tools.files import apply_conandata_patches, export_conandata_patches, get
import os

class QHotkey(ConanFile):
    name = "qhotkey"
    description = "A global shortcut/hotkey for Desktop Qt-Applications."
    license = "BSD-3-clause"
    homepage = "https://github.com/Skycoder42/QHotkey"
    package_type = "library"

    settings = "os", "arch", "compiler", "build_type"
    options = {
        "shared": [True, False],
        "fPIC": [True, False],
    }
    default_options = {
        "shared": False,
        "fPIC": True,
    }

    def export_sources(self):
        export_conandata_patches(self)

    def source(self):
        get(self, **self.conan_data["sources"][self.version], strip_root=True)
        apply_conandata_patches(self)

    def package_id(self):
        # Qt is not a Conan dependency, so its version must be part of the package id explicitly
        self.info.conf.define("user.gonnect:qt_version", self.conf.get("user.gonnect:qt_version"))

    def layout(self):
        cmake_layout(self)

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()
        tc = CMakeToolchain(self)
        tc.variables['QT_DEFAULT_MAJOR_VERSION '] = 6
        tc.generate()

    def build(self):
        apply_conandata_patches(self)
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        cmake = CMake(self)
        cmake.install()

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "QHotkey")
        self.cpp_info.set_property("cmake_target_name", "QHotkey")
        self.cpp_info.libs = ["QHotkey"]
        self.cpp_info.includedirs.append(os.path.join("include"))
