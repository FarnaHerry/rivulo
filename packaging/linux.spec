%global __os_install_post %{nil}
%global debug_package %{nil}
Name: rivulo
Version: @VERSION@
Release: 1
Summary: Desktop download manager built with HuxerUI
License: MIT AND GPL-2.0-or-later AND BSD-3-Clause
URL: https://github.com/FarnaHerry/rivulo
Requires: gtk4 >= 4.14, libepoxy, libsoup3, xdg-utils
Requires(post): coreutils, grep
Requires(postun): coreutils
AutoProv: no

%description
Rivulo download manager with the standalone aria2-next engine.
Configures the signed Rivulo DNF repository for system updates when absent.

%install
mkdir -p "%{buildroot}"
cp -a "@TREE@/." "%{buildroot}/"

%post
@POST@

%postun
@POSTUN@

%files
/opt/rivulo
/usr/bin/rivulo
/usr/share/rivulo
/usr/share/applications/rivulo.desktop
/usr/share/icons/hicolor/64x64/apps/rivulo.png
/usr/share/icons/hicolor/128x128/apps/rivulo.png
/usr/share/icons/hicolor/512x512/apps/rivulo.png
