import os
import re
import shutil
from conan import ConanFile
from conan.tools.files import get, load, save, rmdir, copy, apply_conandata_patches, export_conandata_patches, collect_libs
from conan.tools.layout import basic_layout
from conan.tools.apple import fix_apple_shared_install_name
from conan.tools.microsoft import is_msvc
from conan.tools.cmake import CMakeToolchain, CMakeDeps, CMake
from conan.errors import ConanInvalidConfiguration

required_conan_version = ">=2"


class PjSIPConan(ConanFile):
    name = "pjproject"
    description = "A set of functions for use by applications that allow users to edit command lines as they are typed in"
    topics = ("sip", "communication")
    license = "GPL-2.0"
    homepage = "http://www.pjsip.org"
    url = "https://github.com/pjsip/pjproject"

    package_type = "library"
    settings = "os", "arch", "compiler", "build_type"
    options = {
        "shared": [True, False],
        "fPIC": [True, False],
        "with_uuid": [True, False],
        "with_opus": [True, False],
        "with_amr": [True, False],
        "with_webrtc_aec3": [True, False],
        "with_samplerate": [True, False],
        "with_ext_sound": [True, False],
        "with_video": [True, False],
        "with_floatingpoint": [True, False],
    }
    default_options = {
        "shared": False,
        "fPIC": True,
        "with_uuid": True,
        "with_opus": True,
        "with_amr": True,
        "with_webrtc_aec3": True,
        "with_samplerate": False,
        "with_ext_sound": True,
        "with_video": False,
        "with_floatingpoint": True,
    }

    languages = "C"

    def requirements(self):
        if self.settings.os != "Macos":
            self.requires("openssl/3.5.4")

        if self.options.with_uuid:
            self.requires("libuuid/1.0.3")
        if self.options.with_samplerate:
            self.requires("libsamplerate/0.2.2")
        if self.options.with_opus:
            self.requires("opus/1.6.1")
        if self.options.with_amr:
            self.requires("opencore-amr/0.1.6")
            if self.settings.os != "Windows":
                self.requires("vo-amrwbenc/0.1.3")

    def config_options(self):
        if self.settings.os == "Windows":
            del self.options.fPIC

    def layout(self):
        basic_layout(self, src_folder="src")

    def validate(self):
        if is_msvc(self) and self.options.shared:
            raise ConanInvalidConfiguration("pjproject does not support shared libraries with MSVC")

    def export_sources(self):
        export_conandata_patches(self)

    def source(self):
        get(self, **self.conan_data["sources"][self.version], strip_root=True)

    def generate(self):
        # Tweak to avoid pjproject's cmake mimic to pick up it's own finders
        deps = CMakeDeps(self)
        for dep in ("libuuid", "opus", "opencore-amr", "vo-amrwbenc", "libsamplerate"):
            deps.set_property(dep, "cmake_find_mode", "none")
        deps.generate()

        tc = CMakeToolchain(self)
        tc.cache_variables["CMAKE_FIND_PACKAGE_PREFER_CONFIG"] = False
        tc.cache_variables["CMAKE_TRY_COMPILE_CONFIGURATION"] = str(self.settings.build_type)
        tc.cache_variables["PJ_BUILD_APPS"] = False
        tc.cache_variables["BUILD_TESTING"] = False
        tc.cache_variables["PJLIB_WITH_LIBUUID"] = bool(self.options.with_uuid)

        if self.options.with_uuid:
            tc.cache_variables["UUID_ROOT"] = self.dependencies["libuuid"].package_folder

        tc.cache_variables["PJLIB_WITH_FLOATING_POINT"] = bool(self.options.with_floatingpoint)

        if self.settings.os == "Macos":
            tc.cache_variables["PJLIB_WITH_SSL"] = "apple"
        else:
            tc.cache_variables["PJLIB_WITH_SSL"] = "openssl"

        tc.cache_variables["PJMEDIA_WITH_OPUS_CODEC"] = bool(self.options.with_opus)
        if self.options.with_opus:
            tc.cache_variables["OPUS_ROOT"] = self.dependencies["opus"].package_folder

        with_amrwb = self.options.with_amr and self.settings.os != "Windows"
        tc.cache_variables["PJMEDIA_WITH_OPENCORE_AMRNB_CODEC"] = bool(self.options.with_amr)
        tc.cache_variables["PJMEDIA_WITH_OPENCORE_AMRWB_CODEC"] = bool(with_amrwb)
        if self.options.with_amr:
            amr = self.dependencies["opencore-amr"].package_folder
            tc.cache_variables["OpenCoreAMRNB_ROOT"] = amr
        if with_amrwb:
            tc.cache_variables["OpenCoreAMRWB_ROOT"] = amr
            tc.cache_variables["VisualOnAMRWBEnc_ROOT"] = self.dependencies["vo-amrwbenc"].package_folder

        if self.options.with_samplerate:
            tc.cache_variables["PJMEDIA_WITH_RESAMPLE"] = "libsamplerate"
            tc.cache_variables["SampleRate_ROOT"] = self.dependencies["libsamplerate"].package_folder

        tc.cache_variables["PJMEDIA_WITH_WEBRTC_AEC3"] = bool(self.options.with_webrtc_aec3)
        tc.cache_variables["PJMEDIA_WITH_VIDEO"] = bool(self.options.with_video)

        # Mimic autoconf's --enable-ext-sound
        if self.options.with_ext_sound:
            tc.cache_variables["PJMEDIA_WITH_AUDIODEV_ALSA"] = False
            tc.cache_variables["PJMEDIA_WITH_AUDIODEV_COREAUDIO"] = False
            tc.cache_variables["PJMEDIA_WITH_AUDIODEV_PORTAUDIO"] = False
            tc.cache_variables["PJMEDIA_WITH_AUDIODEV_WMME"] = False
            tc.cache_variables["PJMEDIA_WITH_AUDIODEV_WASAPI"] = False

        tc.generate()

    def makeSiteConfig(self, root):
        include_dir = os.path.join(root, 'pjlib/include/pj')
        shutil.copy(os.path.join(include_dir, 'config_site_sample.h'),
                    os.path.join(include_dir, 'config_site.h'))
        with open(os.path.join(include_dir, 'config_site.h'), 'a') as file:
            file.write('\n\n#define PJ_HAS_IPV6 1\n')
            file.write('\n\n#define PJMEDIA_HAS_RTCP_XR 1\n')
            file.write('\n\n#define PJMEDIA_HAS_DTMF_FLASH 0\n')
            file.write('\n\n#define PJSIP_MAX_PKT_LEN 8192\n')
            file.write('\n\n#define PJMEDIA_RTP_PT_TELEPHONE_EVENTS 101\n')
            file.write('\n\n#define PJSIP_TCP_KEEP_ALIVE_INTERVAL 30\n')
            file.write('\n\n#define PJMEDIA_AUTO_LINK_OPENCORE_AMR_LIBS 0\n')

            if self.settings.os == "Linux":
                file.write('\n\n#define PJMEDIA_SRTP_HAS_AES_GCM_256 1\n')
                file.write('\n\n#define PJMEDIA_SRTP_HAS_AES_GCM_128 1\n')

    def build(self):
        apply_conandata_patches(self)
        self.makeSiteConfig(self.source_folder)

        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        copy(self, "COPYING", src=self.source_folder, dst=os.path.join(self.package_folder, "licenses"))

        cmake = CMake(self)
        cmake.install()

        # Memorize the compile definitions that have been generated into the pc file
        pc_file = os.path.join(self.package_folder, "lib", "pkgconfig", "libpjproject.pc")
        cflags = re.search(r"^Cflags:(.*)$", load(self, pc_file), re.MULTILINE).group(1)
        defines = re.findall(r"-D(\S+)", cflags)
        save(self, os.path.join(self.package_folder, "res", "pjproject-defines.txt"), "\n".join(defines))

        rmdir(self, os.path.join(self.package_folder, "lib", "pkgconfig"))
        rmdir(self, os.path.join(self.package_folder, "lib", "cmake"))
        rmdir(self, os.path.join(self.package_folder, "share"))
        fix_apple_shared_install_name(self)

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "Pj")
        self.cpp_info.set_property("cmake_target_name", "Pj::pjsua2")
        self.cpp_info.set_property("pkg_config_name", "libpjproject")

        defines = os.path.join(self.package_folder, "res", "pjproject-defines.txt")
        self.cpp_info.defines = load(self, defines).split()

        # Find bundled third party libs (shared)
        third_party_dir = os.path.join("lib", "pjproject", "third_party")
        self.cpp_info.libdirs = ["lib", third_party_dir]

        # Fake link order
        lib_names = ["pjsua2", "pjsua", "pjsip-ua", "pjsip-simple", "pjsip", "pjmedia-codec",
                     "pjmedia-videodev", "pjmedia-audiodev", "pjmedia", "pjnath", "pjlib-util", "pj",
                     "ilbc", "gsm", "g7221", "webrtc_aec3", "webrtc", "speex", "resample", "srtp", "yuv"]
        installed_libs = set(collect_libs(self, "lib")) | set(collect_libs(self, third_party_dir))
        postfix = f"-{self.settings.build_type}"

        libs = []
        for name in lib_names:
            for candidate in (name, "lib" + name, name + postfix, "lib" + name + postfix):
                if candidate in installed_libs:
                    libs.append(candidate)
                    break

        if "pjsua2" not in libs and "libpjsua2" not in [lib.removesuffix(postfix) for lib in libs]:
            raise ConanException(f"pjproject libraries not found, installed: {sorted(installed_libs)}")

        self.cpp_info.libs = libs

        if self.settings.os in ["Linux", "FreeBSD"]:
            self.cpp_info.system_libs = ["pthread", "stdc++", "rt", "m"]
        elif self.settings.os == "Windows":
            self.cpp_info.system_libs = ["ws2_32", "mswsock", "ole32", "winmm", "iphlpapi", "bcrypt"]
        elif self.settings.os == "Macos":
            self.cpp_info.frameworks = ["Security", "Network", "Foundation"]
