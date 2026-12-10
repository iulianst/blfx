// blfx_hostile_corpus <directory>: writes blfx's hostile inputs as labelled
// files, <id>.blf each, and manifest.tsv giving each file's defect class and
// the outcome expected from the C interface and the C++ reader in strict and
// recovery mode (hostile_corpus.hpp). Built with the tests only. Exit status
// 0 when every file was written, 1 when one could not be, 2 for a wrong
// command line.
#include "hostile_corpus.hpp"

#include <exception>
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: blfx_hostile_corpus <directory>\n";
    return 2;
  }
  try {
    const std::size_t n = blfx::test::hostile::write_corpus(argv[1]);
    std::cout << n << " files and manifest.tsv written to " << argv[1] << '\n';
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "blfx_hostile_corpus: " << e.what() << '\n';
    return 1;
  }
}
