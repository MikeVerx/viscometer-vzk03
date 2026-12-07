No binary is published by this source package. Run the build workflow first.
Publish only a hardware-verified application binary (not merged flash image),
with filename vzk03-MAJOR.MINOR.PATCH.bin and manifest.txt:
MAJOR.MINOR.PATCH\n<size in bytes>\n<lowercase SHA256>\n
The controller refuses downgrades, wrong sizes, wrong checksums, and TLS errors.
