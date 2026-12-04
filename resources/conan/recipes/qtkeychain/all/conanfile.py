from conan import ConanFile
from conan.tools.cmake import CMakeToolchain, CMake, cmake_layout, CMakeDeps
from conan.tools.files import apply_conandata_patches, export_conandata_patches, get


class QtKeychain(ConanFile):
    name = "qtkeychain"
    description = "Qt Library to access system keychains"
    license = "Modified BSD License"
    homepage = "https://github.com/frankosterfeld/qtkeychain"        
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

    def config_options(self):
        if self.settings.os == "Windows":
            del self.options.fPIC

    def package_id(self):
        # Qt is not a Conan dependency, so its version must be part of the package id explicitly
        self.info.conf.define("user.gonnect:qt_version", self.conf.get("user.gonnect:qt_version"))

    def layout(self):
        cmake_layout(self)

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()
        tc = CMakeToolchain(self)
        tc.variables['BUILD_WITH_QT6'] = True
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
        self.cpp_info.set_property("cmake_file_name", "Qt6Keychain")
        self.cpp_info.set_property("cmake_target_name", "qt6keychain")
        self.cpp_info.set_property("cmake_find_mode", "both")
        self.cpp_info.libs = ["qt6keychaind" if self.settings.os == "Windows" and self.settings.build_type == "Debug" else "qt6keychain"]
