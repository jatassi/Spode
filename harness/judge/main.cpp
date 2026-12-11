// spode-judge: compares a candidate run with a golden. See README.md.
#include <iostream>

#include "judge.h"

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: spode-judge <golden> <candidate>\n";
        return 2;
    }
    return spode::judge::judge_files(argv[1], argv[2], std::cout);
}
