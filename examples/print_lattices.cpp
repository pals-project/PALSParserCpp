#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/PALSParserCpp.h"

// Prints one of the trees parse_and_expand_PALS() returned. A handle is NULL
// when there is nothing to show (the file could not be read or parsed), and
// tree_to_string() returns NULL for it, so that is checked before printing.
static void print_tree(const char* title, YAMLTreeHandle tree) {
    std::cout << "========== Printing " << title << " ==========" << std::endl;
    char* text = tree_to_string(tree);
    std::cout << (text ? text : "(none)") << std::endl << "\n\n";
    yaml_free_string(text);
}

static bool is_readable(const std::string& path) {
    return static_cast<bool>(std::ifstream(path));
}

int main(int argc, char* argv[]) {
    const char* file_name = nullptr;
    const char* root_lattice = "";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-lat") == 0) {
            if (i + 1 < argc) {
                root_lattice = argv[++i];
            } else {
                std::cerr << "Error: -lat requires an argument" << std::endl;
                return 1;
            }
        } else {
            file_name = argv[i];
        }
    }

    if (!file_name) {
        std::cerr << "Usage: " << argv[0] << " <file> [-lat <root_lattice>]" << std::endl;
        return 1;
    }

    // The argument is a path to the lattice file. When nothing is there, it is
    // looked for in lattice_files/ instead, so that `print_lattices
    // ex.pals.yaml` works from build/.
    std::string file_path = file_name;
    if (!is_readable(file_path)) {
        std::string in_lattice_files = std::string("../lattice_files/") + file_name;
        if (is_readable(in_lattice_files)) file_path = in_lattice_files;
    }

    struct lattices lat = parse_and_expand_PALS(file_path.c_str(), root_lattice);

    for (size_t i = 0; i < lat.problems.count; ++i) {
        const struct problem& p = lat.problems.items[i];
        std::cerr << (p.severity == PROBLEM_ERROR ? "Error" : "Warning") << ": "
                  << p.message;
        if (p.path && *p.path) std::cerr << " [" << p.path << "]";
        std::cerr << std::endl;
    }

    print_tree("original lattice", lat.original);
    print_tree("combined lattice", lat.combined);
    print_tree("expanded lattice", lat.expanded);
    print_tree("full expanded lattice", lat.full_expanded);
    print_tree("adjunct", lat.adjunct);

    // A NULL original means the file could not be read or parsed at all.
    const int status = lat.original ? 0 : 1;

    delete_tree(lat.original);
    delete_tree(lat.combined);
    delete_tree(lat.expanded);
    delete_tree(lat.full_expanded);
    delete_tree(lat.adjunct);
    free_lattice_problems(lat.problems);
    return status;
}
