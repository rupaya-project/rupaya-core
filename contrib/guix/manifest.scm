;; Everything a release build may use (T117, R-12). `guix-build` runs in a pure container with
;; only these packages, at the Guix commit pinned in channels.scm, so every signer's toolchain is
;; bit-for-bit the same.
(specifications->manifest
 (list "gcc-toolchain@13"   ; C99 core + RandomX's C++; static glibc and libstdc++
       "cmake-minimal"
       "make"
       "python-minimal"     ; embeds test vectors for device builds
       "bash-minimal"
       "coreutils"
       "findutils"
       "sed"
       "grep"
       "tar"
       "gzip"
       "binutils"))
