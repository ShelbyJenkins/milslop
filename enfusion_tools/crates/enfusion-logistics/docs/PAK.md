# enfusion-logistics PAK module

The `pak` feature writes uncompressed archives from loose files or explicit
virtual paths, declared lengths, and entry readers. The writer rejects
duplicate paths, file-directory conflicts, length mismatches, format
overflows, and existing outputs.

Directory packing rejects links, reparse points, unrepresentable PAK names,
source changes during writing, and destinations inside the source tree. The
command-line entry point is `game-data-pak pack SOURCE_DIRECTORY NEW_ARCHIVE`.
