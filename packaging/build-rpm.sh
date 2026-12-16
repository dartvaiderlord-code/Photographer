#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
spec=packaging/photographer.spec
version=$(awk '/^Version:/ { print $2 }' "$spec")
top="$PWD/build/rpm"
mkdir -p "$top"/BUILD "$top"/SOURCES "$top"/SPECS "$top"/RPMS "$top"/SRPMS dist
tar -czf "$top/SOURCES/photographer-$version.tar.gz" \
    --transform="s,^,photographer-$version/," Makefile LICENSE README.md data src tests packaging
rpmbuild --define "_topdir $top" -ba "$spec"
cp "$top"/RPMS/*/photographer-"$version"-*.rpm "$top"/SRPMS/photographer-"$version"-*.src.rpm dist/
cd dist
sha256sum photographer-"$version"-*.rpm > SHA256SUMS
sha256sum -c SHA256SUMS
