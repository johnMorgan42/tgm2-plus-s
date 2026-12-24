#!/bin/sh
# Build an sh-elf GCC in /opt/sh from Ubuntu 24.04's source packages. Run as root.
set -e
apt-get install -y build-essential flex bison texinfo libgmp-dev libmpfr-dev libmpc-dev binutils-source gcc-13-source
W=$(mktemp -d); cd "$W"
tar xf /usr/src/binutils/binutils-*.tar.xz
tar xf /usr/src/gcc-13/gcc-13*.tar.xz
mkdir bb gb
(cd bb && ../binutils-*/configure --target=sh-elf --prefix=/opt/sh --disable-nls --disable-werror --disable-gdb --disable-sim --disable-gprofng \
  && make -j"$(nproc)" MAKEINFO=true && make install MAKEINFO=true)
PATH=/opt/sh/bin:$PATH; export PATH
(cd gb && ../gcc-13*/configure --target=sh-elf --prefix=/opt/sh --enable-languages=c --without-headers --with-newlib --disable-nls \
  --disable-shared --disable-threads --disable-libssp --disable-libquadmath --disable-libgomp --disable-libatomic --with-cpu=m2 \
  --with-multilib-list=m2 --disable-bootstrap \
  && make -j"$(nproc)" MAKEINFO=true all-gcc all-target-libgcc && make MAKEINFO=true install-gcc install-target-libgcc)
echo 'Done. Add /opt/sh/bin to PATH.'
