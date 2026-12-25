# The tests of UAX #9

`BidiTest.txt` and `BidiCharacterTest.txt` of Unicode 18.0.0, as Unicode publishes them in
<https://www.unicode.org/Public/18.0.0/ucd/>. They are 15 MB, so they are compressed here, and `cmake/unicode_tests.cmake`
unpacks them in the folder of the build. Only `bidi_unicode_test` reads them. Their license is the one of the other files of
`data/unicode/`: Unicode License V3, in `THIRD_PARTY_NOTICES.md`.

A new version is a new package, made in the folder that has the two files, always with the same bytes:

```sh
printf 'BidiCharacterTest.txt\nBidiTest.txt\n' |
  tar --format=ustar --owner=0 --group=0 --numeric-owner --mode=u=rw,go=r --mtime='1970-01-01 00:00:00Z' \
    --no-recursion -cf - -T - | xz -9e -T1 > bidi.tar.xz
```
