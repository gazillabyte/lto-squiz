# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
Name:           lto-squiz-cli
Version:        1.0.7
Release:        1%{?dist}
Provides:       lto-squiz = %{version}-%{release}
Obsoletes:      lto-squiz < 1.0.7-1
Summary:        Read cartridge memory through LTO tape drives and libraries

# Application/layout adaptation and JSON/spdlog: MIT; Boost: BSL-1.0;
# header-only CLI11: BSD-3-Clause. Runtime libraries are system dependencies.
License:        MIT AND BSL-1.0 AND BSD-3-Clause
URL:            https://github.com/gazillabyte/lto-squiz
Source0:        https://github.com/gazillabyte/lto-squiz/archive/refs/tags/v%{version}.tar.gz#/lto-squiz-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  cmake
BuildRequires:  cmake-rpm-macros
BuildRequires:  ninja-build
BuildRequires:  cmake(CLI11)
BuildRequires:  cmake(yaml-cpp)
BuildRequires:  cmake(nlohmann_json) >= 3.11
BuildRequires:  cmake(spdlog)
BuildRequires:  boost-devel
BuildRequires:  pkgconfig(libcurl)
BuildRequires:  pkgconfig(ncurses)
BuildRequires:  sg3_utils-devel
BuildRequires:  python3
BuildRequires:  python3-pyte
BuildRequires:  openssl

%description
LTO Squiz reads Medium Auxiliary Memory (MAM) through stand-alone tape drives
or library changers and drives. It identifies supported cartridge metadata,
LTFS and Squiz application data, saves UTF-8 JSON and optionally uploads it
over HTTPS. A curses helper creates YAML configuration. CM user-data updates
are disabled by default and require explicit permission. Library scans return
each cartridge before report delivery. Reader hardware and backup data are
not configured or modified during package installation.

%prep
%autosetup -n lto-squiz-%{version}
# Linux uses libc fnmatch; do not compile or install the Windows-only matcher.
rm -rf third_party/glob
# Keep installed documentation in the Unix text format.
sed -i 's/\r$//' README.md cli.md cm-application-data.md

%build
%cmake -G Ninja -DLTO_SQUIZ_BUILD_DESKTOP=OFF \
    -DLTO_SQUIZ_BUILD_CLI=ON -DLTO_SQUIZ_USE_SYSTEM_FNMATCH=ON \
    -DBUILD_TESTING=ON
%cmake_build

%install
%cmake_install

%check
# Fixtures, PTY and localhost HTTPS only; never open physical tape devices.
%ctest --output-on-failure

%files
%license %{_licensedir}/%{name}/
%doc README.md cli.md cm-application-data.md
%{_bindir}/lto-squiz
%{_mandir}/man1/lto-squiz.1*

%changelog
* Fri Dec 25 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.7-1
- Add the optional mixed C++ and Rust build

* Thu Dec 17 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.6-1
- Restore compact MAM002 decoding and share CM sizing through LTO-10

* Thu Dec 17 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.5-2
- Rename the RPM to lto-squiz-cli and support upgrades from lto-squiz.

* Thu Dec 17 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.5-1
- Read live IBM cartridge memory and list LTO generation in unassigned inventory.

* Wed Dec 16 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.4-1
- Add the optional unassigned tape list and HTTP response diagnostics.

* Tue Dec 15 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.3-1
- Unify cartridge JSON creation, add structural validation and improve library recovery.

* Mon Dec 14 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.2-1
- Release desktop and CLI guides, shared decoding and Squiz reports

* Sun Dec 13 2026 GazillaByte <gerard.nicol@gazillabyte.com> - 1.0.1-1
- Initial Fedora packaging with system libraries, synthetic tests and manual
