#include "test_helpers.h"

// `set` commands: parameter-values-and-controllers.md (s:set) for the syntax,
// and top-level.md (s:facility) for where a set acts depending on whether it
// sits in `facility` or `post_expansion`.

namespace {

std::vector<std::string> problem_messages(const struct lattices& lat) {
    std::vector<std::string> msgs;
    for (size_t i = 0; i < lat.problems.count; ++i)
        msgs.emplace_back(lat.problems.items[i].message);
    return msgs;
}

std::string joined(const struct lattices& lat) {
    std::string s;
    for (const std::string& m : problem_messages(lat)) s += m + "; ";
    return s;
}

bool any_contains(const std::vector<std::string>& msgs, const char* needle) {
    for (const std::string& m : msgs)
        if (m.find(needle) != std::string::npos) return true;
    return false;
}

void free_all(struct lattices& lat) {
    free_lattice_problems(lat.problems);
    delete_tree(lat.original);
    delete_tree(lat.combined);
    delete_tree(lat.expanded);
    delete_tree(lat.full_expanded);
    delete_tree(lat.adjunct);
}

// A file whose `facility` list is exactly `body` (10-space indented entries),
// followed by a lattice built from the beamline named `line_name` and a `use`,
// and then a `post_expansion` list holding `post` when that is not empty.
std::string facility_file(const std::string& body, const char* line_name,
                          const std::string& post = "") {
    return "PALS:\n"
           "  facility:\n" +
           body + "    - lat1:\n"
                  "        kind: Lattice\n"
                  "        branches:\n"
                  "          - " +
           line_name +
           "\n"
           "    - use: \"lat1\"\n" +
           (post.empty() ? "" : "  post_expansion:\n" + post);
}

// The value of `group.param` on the `index`-th element named `ele` in the
// expanded lattice (index 0 being the first).
double nth_param(YAMLTreeHandle t, const char* ele, size_t index,
                 const char* group, const char* param) {
    std::vector<YAMLNodeId> hits;
    std::vector<YAMLNodeId> stack{get_root(t)};
    while (!stack.empty()) {
        YAMLNodeId n = stack.back();
        stack.pop_back();
        char* k = get_node_key(t, n);
        if (k && std::string(k) == ele) hits.push_back(n);
        yaml_free_string(k);
        // Push children in reverse so the walk visits them in document order.
        size_t sz = get_size(t, n);
        for (size_t i = sz; i-- > 0;) stack.push_back(get_child_by_index(t, n, i));
    }
    REQUIRE(hits.size() > index);
    YAMLNodeId e = hits[index];
    YAMLNodeId g = group ? get_child_by_key(t, e, group) : e;
    REQUIRE(g != YAML_NULL_ID);
    return num_val(t, get_child_by_key(t, g, param));
}

double one_param(YAMLTreeHandle t, const char* ele, const char* group,
                 const char* param) {
    return nth_param(t, ele, 0, group, param);
}

// Whether the first element named `ele` carries `group.param` at all.
bool has_param(YAMLTreeHandle t, const char* ele, const char* group,
               const char* param) {
    YAMLNodeId e = find_by_key(t, ele);
    REQUIRE(e != YAML_NULL_ID);
    YAMLNodeId g = get_child_by_key(t, e, group);
    if (g == YAML_NULL_ID) return false;
    return get_child_by_key(t, g, param) != YAML_NULL_ID;
}

// A beamline holding one BeginningEle plus whatever `body` adds.
const char* BEGIN_ENTRY =
    "          - begin:\n"
    "              kind: BeginningEle\n"
    "              ReferenceP:\n"
    "                species_ref: \"electron\"\n"
    "                E_tot_ref: 1.0e9\n";

}  // namespace

TEST_CASE("a set writes every element its pattern matches",
          "[expr][lattices][set]") {
    // s:set: `PARAMETER` is the current value of the parameter being written
    // and `SELF` reaches the rest of the element.
    const std::string doc =
        facility_file(std::string(
                      "    - B1a:\n"
                      "        kind: Bend\n"
                      "        length: 1.0\n"
                      "        BendP:\n"
                      "          e1: 0.1\n"
                      "          g_ref: 0.02\n"
                      "    - B1b:\n"
                      "        kind: Bend\n"
                      "        length: 1.0\n"
                      "        BendP:\n"
                      "          e1: 0.3\n"
                      "          g_ref: 0.02\n"
                      "    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n") +
                      BEGIN_ENTRY +
                      "          - B1a\n"
                      "          - B1b\n"
                      "          - Q1\n"
                      "    - set:\n"
                      "        parameter: B1.*>BendP.e1\n"
                      "        value: 2*PARAMETER + atan(SELF>BendP.g_ref)\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    REQUIRE(close(one_param(lat.full_expanded, "B1a", "BendP", "e1"),
                  2 * 0.1 + std::atan(0.02)));
    REQUIRE(close(one_param(lat.full_expanded, "B1b", "BendP", "e1"),
                  2 * 0.3 + std::atan(0.02)));

    free_all(lat);
}

TEST_CASE("a set only reaches elements defined before it",
          "[expr][lattices][set]") {
    // Q2 is defined after the set, so the set does not touch it.
    const std::string doc =
        facility_file("    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.1\n"
                      "    - set:\n"
                      "        parameter: Q.*>MagneticMultipoleP.Kn1L\n"
                      "        value: PARAMETER + 0.02\n"
                      "    - Q2:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.1\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - Q1\n"
                      "          - Q2\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    REQUIRE(close(one_param(lat.full_expanded, "Q1", "MagneticMultipoleP", "Kn1L"),
                  0.12));
    REQUIRE(close(one_param(lat.full_expanded, "Q2", "MagneticMultipoleP", "Kn1L"),
                  0.1));

    free_all(lat);
}

namespace {

// The example of names.md (s:name.matching), as a whole file: `q1` defined as a
// facility entry, a second `q1` written inside `myline`, and a branch
// inheriting myline so expansion makes a third. `body` is the facility entries
// that follow, and `post` the post_expansion list, which is where each test
// puts its sets.
std::string facility_qualifier_file(const std::string& body,
                                    const std::string& post = "") {
    return "PALS:\n"
           "  facility:\n"
           "    - q1:\n"
           "        kind: Quadrupole\n"
           "        length: 0.1\n"
           "    - myline:\n"
           "        kind: BeamLine\n"
           "        line:\n" +
           std::string(BEGIN_ENTRY) +
           "          - q1:\n"
           "              length: 0.9\n"
           "    - mylat:\n"
           "        kind: Lattice\n"
           "        branches:\n"
           "          - mybranch:\n"
           "              inherit: myline\n"
           "    - use: \"mylat\"\n" +
           body + (post.empty() ? "" : "  post_expansion:\n" + post);
}

}  // namespace

TEST_CASE("a set on a bare line reference gives it values of its own",
          "[expr][lattices][set]") {
    // `- q1` and `- q1: {length: 0.6}` are the same line entry, the second with
    // room for values the definition does not give it. A set naming the first
    // through its beamline writes it, so the two files expand alike.
    const char* DEF_AND_LINE =
        "PALS:\n"
        "  facility:\n"
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.1\n"
        "    - myline:\n"
        "        kind: BeamLine\n"
        "        line:\n";
    const char* TAIL =
        "    - mylat:\n"
        "        kind: Lattice\n"
        "        branches:\n"
        "          - mybranch:\n"
        "              inherit: myline\n"
        "    - use: \"mylat\"\n";

    const std::string with_set = DEF_AND_LINE + std::string(BEGIN_ENTRY) +
                                 "          - q1\n" + TAIL +
                                 "    - sets:\n"
                                 "        - myline>>q1>length: 0.6\n";
    const std::string written_out = DEF_AND_LINE + std::string(BEGIN_ENTRY) +
                                    "          - q1:\n"
                                    "              length: 0.6\n" +
                                    TAIL;

    struct lattices a = expand_PALS_string(with_set.c_str(), nullptr);
    struct lattices b = expand_PALS_string(written_out.c_str(), nullptr);
    REQUIRE(joined(a) == "");
    REQUIRE(joined(b) == "");

    REQUIRE(close(one_param(a.full_expanded, "q1", nullptr, "length"), 0.6));
    REQUIRE(close(one_param(b.full_expanded, "q1", nullptr, "length"), 0.6));

    // The definition the reference points at is not what was named, so it keeps
    // the length it was given.
    struct param_value v = get_parameter_value(a.adjunct, "q1>length");
    REQUIRE(v.kind == PARAM_VALUE_NUMBER);
    REQUIRE(close(v.number, 0.1));

    free_all(a);
    free_all(b);
}

TEST_CASE("an unqualified set targets the definition, not the references to it",
          "[expr][lattices][set]") {
    // names.md: before expansion an unqualified name reaches the q1 defined
    // under facility, and every use of it follows along. If the bare `- q1` in
    // the line were written too, its 0.6 would override the definition's 0.7 in
    // the expanded lattice.
    const std::string doc =
        "PALS:\n"
        "  facility:\n"
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.1\n"
        "    - myline:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
        std::string(BEGIN_ENTRY) +
        "          - q1\n"
        "    - mylat:\n"
        "        kind: Lattice\n"
        "        branches:\n"
        "          - mybranch:\n"
        "              inherit: myline\n"
        "    - use: \"mylat\"\n"
        "    - sets:\n"
        "        - q1>length: 0.7\n";

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "q1", nullptr, "length"), 0.7));

    free_all(lat);
}

TEST_CASE("an unqualified set writes the facility definition only",
          "[expr][lattices][set]") {
    // names.md: before expansion `q1` names the definition standing under
    // facility, not the q1 item in myline, which only uses it. The item gets
    // the definition's parameters at branch expansion but keeps its own length.
    const std::string doc =
        facility_qualifier_file("    - sets:\n"
                                "        - q1>length: 0.4\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    struct param_value v = get_parameter_value(lat.adjunct, "q1>length");
    REQUIRE(v.kind == PARAM_VALUE_NUMBER);
    REQUIRE(close(v.number, 0.4));

    // The q1 item in myline keeps the length it sets itself.
    REQUIRE(close(one_param(lat.full_expanded, "q1", nullptr, "length"), 0.9));

    free_all(lat);
}

TEST_CASE("a post_expansion set writes the expanded lattice, not the definitions",
          "[expr][lattices][set]") {
    const std::string doc = facility_qualifier_file(
        "", "    - sets:\n"
            "        - q1>length: 0.5\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    REQUIRE(close(one_param(lat.full_expanded, "q1", nullptr, "length"), 0.5));
    struct param_value v = get_parameter_value(lat.adjunct, "q1>length");
    REQUIRE(v.kind == PARAM_VALUE_NUMBER);
    REQUIRE(close(v.number, 0.1));

    free_all(lat);
}

TEST_CASE("a set creates a parameter that defaults to zero",
          "[expr][lattices][set]") {
    // s:lattice.expand: an unwritten parameter of a known element reads as zero,
    // so `PARAMETER + 0.02` on an element with no MagneticMultipoleP is 0.02.
    const std::string doc =
        facility_file("    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - set:\n"
                      "        parameter: Q1>MagneticMultipoleP.Kn0\n"
                      "        value: PARAMETER + 0.02\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) + "          - Q1\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "Q1", "MagneticMultipoleP", "Kn0"),
                  0.02));

    free_all(lat);
}

TEST_CASE("PARAMETER on a line item reads the item's own value or the default",
          "[expr][lattices][set]") {
    // s:set: before branch expansion a line item that only uses an element has
    // just the values written on the item itself. So for the first q1, which
    // writes no Kn1L, PARAMETER is the default (zero), not the definition's
    // 0.375; for the second it is the item's own 0.7. The values the set writes
    // on the items then override the definition's at expansion.
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.375\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1\n"
                      "          - q1:\n"
                      "              MagneticMultipoleP:\n"
                      "                Kn1L: 0.7\n"
                      "    - set:\n"
                      "        parameter: main>>q1>MagneticMultipoleP.Kn1L\n"
                      "        value: PARAMETER + 0.01\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 0, "MagneticMultipoleP",
                            "Kn1L"),
                  0.01));
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 1, "MagneticMultipoleP",
                            "Kn1L"),
                  0.71));

    free_all(lat);
}

TEST_CASE("PARAMETER on an unset parameter with a null default is an error",
          "[expr][lattices][set][problems]") {
    // s:set: an unwritten parameter's PARAMETER is its default, and a `null`
    // default (ApertureP.x_min, aperture.md) is no value at all. The line item
    // does not get the definition's x_min until branch expansion, so the set
    // reads the item's unwritten x_min and must report it.
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        ApertureP:\n"
                      "          x_min: -0.02\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1\n"
                      "    - set:\n"
                      "        parameter: main>>q1>ApertureP.x_min\n"
                      "        value: PARAMETER + 0.01\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(any_contains(problem_messages(lat),
                         "PARAMETER has no value -- the value of 'x_min' is "
                         "null"));
    // Nothing was written, so the item gets the definition's value.
    REQUIRE(close(one_param(lat.full_expanded, "q1", "ApertureP", "x_min"),
                  -0.02));

    free_all(lat);
}

TEST_CASE("PARAMETER on a parameter written as null is an error",
          "[expr][lattices][set][problems]") {
    // s:set: it is an error if PARAMETER is used when the value of the
    // parameter being set is `null`. Here the null is written, not defaulted.
    // This used to be reported as "unknown constant or variable 'PARAMETER'".
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        ApertureP:\n"
                      "          x_min: null\n"
                      "    - set:\n"
                      "        parameter: q1>ApertureP.x_min\n"
                      "        value: PARAMETER + 0.01\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) + "          - q1\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    REQUIRE(any_contains(msgs, "PARAMETER has no value -- the value of 'x_min' "
                               "is null"));
    REQUIRE_FALSE(any_contains(msgs, "unknown constant or variable"));

    free_all(lat);
}

TEST_CASE("reading a not-yet-derived parameter in a set is an error",
          "[expr][lattices][set][problems]") {
    // The second example of s:lattice.expand: Q1's Bs1 will be derived from its
    // Ks1 and the reference momentum, which is not known when the set runs, so
    // reading Bs1 here is an error rather than reading zero.
    const std::string doc =
        facility_file("    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Ks1: 0.34\n"
                      "    - Q2:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - set:\n"
                      "        parameter: Q2>MagneticMultipoleP.Bs1\n"
                      "        value: Q1>MagneticMultipoleP.Bs1\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - Q1\n"
                      "          - Q2\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(any_contains(problem_messages(lat),
                         "'Q1>MagneticMultipoleP.Bs1' has no value yet"));

    free_all(lat);
}

TEST_CASE("an unwritten parameter with no written family member reads as zero",
          "[expr][lattices][set]") {
    // The same shape as the error case, but with Ks1 left unset: nothing in the
    // family is written, so Bs1 is simply zero and there is no error.
    const std::string doc =
        facility_file("    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - Q2:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - set:\n"
                      "        parameter: Q2>MagneticMultipoleP.Kn1L\n"
                      "        value: Q1>MagneticMultipoleP.Bs1 + 0.5\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - Q1\n"
                      "          - Q2\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "Q2", "MagneticMultipoleP", "Kn1L"),
                  0.5));

    free_all(lat);
}

TEST_CASE("the compact sets form writes each pair", "[expr][lattices][set]") {
    const std::string doc =
        facility_file("    - Q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "    - D1:\n"
                      "        kind: Drift\n"
                      "        length: 1.0\n"
                      "    - sets:\n"
                      "        - Q1>MagneticMultipoleP.Kn1L: 0.25\n"
                      "        - D1>length: 2 * 1.5\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - Q1\n"
                      "          - D1\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "Q1", "MagneticMultipoleP", "Kn1L"),
                  0.25));
    REQUIRE(close(one_param(lat.full_expanded, "D1", nullptr, "length"), 3.0));

    free_all(lat);
}

TEST_CASE("a facility set writes the single definition",
          "[expr][lattices][set]") {
    // top-level.md, s:facility: the repeated element has not been instantiated
    // yet, so the set targets the one definition and all three copies inherit
    // its value.
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.375\n"
                      "    - set:\n"
                      "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                      "        value: PARAMETER * 2\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1:\n"
                      "              repeat: 3\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    for (size_t i = 0; i < 3; ++i)
        REQUIRE(close(nth_param(lat.full_expanded, "q1", i, "MagneticMultipoleP",
                                "Kn1L"),
                      0.75));

    free_all(lat);
}

TEST_CASE("a facility set on a repeated line item reaches every copy",
          "[expr][lattices][set]") {
    // The set writes Kn1L on the line item, not the definition. `repeat` then
    // copies the item, so all three copies carry 0.9 (beamlines.md,
    // s:repetition). It used to copy the definition instead, so the set had no
    // effect and nothing was reported.
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.375\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1:\n"
                      "              repeat: 3\n"
                      "    - set:\n"
                      "        parameter: main>>q1>MagneticMultipoleP.Kn1L\n"
                      "        value: 0.9\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    for (size_t i = 0; i < 3; ++i) {
        REQUIRE(close(nth_param(lat.full_expanded, "q1", i, "MagneticMultipoleP",
                                "Kn1L"),
                      0.9));
        REQUIRE(close(nth_param(lat.full_expanded, "q1", i, nullptr, "length"),
                      0.5));
    }

    free_all(lat);
}

TEST_CASE("a post_expansion set reaches each expanded copy",
          "[expr][lattices][set]") {
    // The point of `post_expansion`: with the lattice built, the three copies of
    // `q1` are separate elements and the set writes each of them. The value used
    // here depends on the copy's own s_position, which only exists after
    // expansion, so it also pins down that the bookkeeper has already run.
    const std::string doc =
        facility_file("    - q1:\n"
                      "        kind: Quadrupole\n"
                      "        length: 0.5\n"
                      "        MagneticMultipoleP:\n"
                      "          Kn1L: 0.375\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1:\n"
                      "              repeat: 3\n",
                      "main",
                      "    - set:\n"
                      "        parameter: lat1>>>q1>MagneticMultipoleP.Kn1L\n"
                      "        value: PARAMETER + SELF>s_position\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    // The copies sit at s = 0, 0.5 and 1.0.
    for (size_t i = 0; i < 3; ++i)
        REQUIRE(close(nth_param(lat.full_expanded, "q1", i, "MagneticMultipoleP",
                                "Kn1L"),
                      0.375 + 0.5 * static_cast<double>(i)));

    free_all(lat);
}

TEST_CASE("a post-expansion set makes the bookkeeper redo the family",
          "[expr][lattices][set]") {
    // Writing Kn1L after the bookkeeper has already derived Bn1L from the old
    // value must not leave the two inconsistent (nor be reported as such): the
    // stale family members are dropped and the second bookkeeper pass rebuilds
    // them. q2 is written out with the value the set gives q1, so the derived
    // Bn1L must come out the same for both.
    const std::string doc =
        facility_file("    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - q1:\n"
                      "              kind: Quadrupole\n"
                      "              length: 0.5\n"
                      "              MagneticMultipoleP:\n"
                      "                Kn1L: 0.375\n"
                      "          - q2:\n"
                      "              kind: Quadrupole\n"
                      "              length: 0.5\n"
                      "              MagneticMultipoleP:\n"
                      "                Kn1L: 0.75\n",
                      "main",
                      "    - set:\n"
                      "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                      "        value: PARAMETER * 2\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    REQUIRE(close(one_param(lat.full_expanded, "q1", "MagneticMultipoleP", "Kn1L"),
                  0.75));
    double b1 = one_param(lat.full_expanded, "q1", "MagneticMultipoleP", "Bn1L");
    double b2 = one_param(lat.full_expanded, "q2", "MagneticMultipoleP", "Bn1L");
    REQUIRE(b1 != 0.0);
    REQUIRE(close_rel(b1, b2));

    free_all(lat);
}

TEST_CASE("a pre-expansion set nullifies the rest of its family",
          "[expr][lattices][set]") {
    // s:set, the interdependent-parameter example verbatim: s1
    // states its sextupole skew component as Ks2, and a set then states the
    // same component as Ks2L. The set nullifies the Ks2 the definition gave, so
    // the two are not left inconsistent -- the component is what the set says,
    // and the bookkeeper derives Ks2 back from it over the element length.
    const std::string doc =
        facility_file("    - s1:\n"
                      "        kind: Sextupole\n"
                      "        length: 0.27\n"
                      "        MagneticMultipoleP:\n"
                      "          Ks2: 0.34\n"
                      "    - set:\n"
                      "        parameter: s1>MagneticMultipoleP.Ks2L\n"
                      "        value: 0.5\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) + "          - s1\n",
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");

    // Only the set's own parameter survives as an input; the nullified Ks2 is
    // no longer something the author asked for.
    REQUIRE(has_param(lat.expanded, "s1", "MagneticMultipoleP", "Ks2L"));
    REQUIRE(!has_param(lat.expanded, "s1", "MagneticMultipoleP", "Ks2"));
    REQUIRE(close(one_param(lat.full_expanded, "s1", "MagneticMultipoleP", "Ks2L"),
                  0.5));
    REQUIRE(close_rel(one_param(lat.full_expanded, "s1", "MagneticMultipoleP",
                                "Ks2"),
                      0.5 / 0.27));

    free_all(lat);
}

TEST_CASE("a post-expansion set that changes a length moves the lattice",
          "[expr][lattices][set]") {
    // "Recalculate floor and reference parameters as needed": lengthening the
    // drift after expansion has to move everything downstream of it.
    const std::string doc =
        facility_file("    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) +
                      "          - d1:\n"
                      "              kind: Drift\n"
                      "              length: 1.0\n"
                      "          - m1:\n"
                      "              kind: Marker\n",
                      "main",
                      "    - set:\n"
                      "        parameter: d1>length\n"
                      "        value: 3.5\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "m1", nullptr, "s_position"), 3.5));
    REQUIRE(close(one_param(lat.full_expanded, "m1", "FloorP", "z"), 3.5));

    free_all(lat);
}

namespace {

// A beamline `main` holding one quadrupole `q1` (Kn1L 0.1) driven by the
// ABSOLUTE controller `ps1`, with `facility_extra` after the beamline (so a
// set there can reach `q1`) and `post` as the post_expansion list.
std::string absolute_controlled_q1(const std::string& facility_extra,
                                   const std::string& post = "") {
    return facility_file("    - ps1:\n"
                         "        kind: Controller\n"
                         "        controls:\n"
                         "          - parameter: q1>MagneticMultipoleP.Kn1L\n"
                         "            expression: 0.9\n"
                             "    - main:\n"
                             "        kind: BeamLine\n"
                             "        line:\n" +
                             std::string(BEGIN_ENTRY) +
                             "          - q1:\n"
                             "              kind: Quadrupole\n"
                             "              length: 0.5\n"
                             "              MagneticMultipoleP:\n"
                             "                Kn1L: 0.1\n"
                             "          - q2:\n"
                             "              kind: Quadrupole\n"
                             "              length: 0.5\n" +
                             facility_extra,
                         "main", post);
}

}  // namespace

TEST_CASE("a post-expansion set of an ABSOLUTE-controlled parameter is an error",
          "[expr][lattices][set][controller][problems]") {
    // s:set: "It is an error for a `set` to target a parameter that is
    // controlled by an ABSOLUTE controller". The controller's value still wins.
    const std::string doc =
        absolute_controlled_q1("", "    - set:\n"
                                   "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                                   "        value: 0.2\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    REQUIRE(msgs.size() == 1);
    REQUIRE(any_contains(msgs, "set 'q1>MagneticMultipoleP.Kn1L': "
                               "q1>MagneticMultipoleP.Kn1L is controlled by an "
                               "ABSOLUTE controller"));
    REQUIRE(close(one_param(lat.full_expanded, "q1", "MagneticMultipoleP", "Kn1L"),
                  0.9));

    free_all(lat);
}

TEST_CASE("a facility set of an ABSOLUTE-controlled parameter is an error",
          "[expr][lattices][set][controller][problems]") {
    const std::string doc =
        absolute_controlled_q1("    - set:\n"
                               "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                               "        value: 0.2\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    REQUIRE(msgs.size() == 1);
    REQUIRE(any_contains(msgs, "is controlled by an ABSOLUTE controller"));

    free_all(lat);
}

TEST_CASE("a set of a parameter interdependent with an ABSOLUTE-controlled "
          "one is an error",
          "[expr][lattices][set][controller][problems]") {
    // Kn1 and Kn1L are one family: writing Kn1 restates the controlled Kn1L.
    const std::string doc =
        absolute_controlled_q1("", "    - set:\n"
                                   "        parameter: q1>MagneticMultipoleP.Kn1\n"
                                   "        value: 0.2\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    REQUIRE(msgs.size() == 1);
    REQUIRE(any_contains(msgs, "and the set writes Kn1, which is "
                               "interdependent with it"));

    free_all(lat);
}

TEST_CASE("a delayed set of an ABSOLUTE-controlled parameter is reported once",
          "[expr][lattices][set][controller][problems]") {
    // The set rule covers it; the "controlled and assigned a delayed
    // evaluation expression" rule is not reported on top.
    const std::string doc =
        absolute_controlled_q1("", "    - set:\n"
                                   "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                                   "        value: expr(0.2)\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    REQUIRE(msgs.size() == 1);
    REQUIRE(any_contains(msgs, "is controlled by an ABSOLUTE controller"));

    free_all(lat);
}

TEST_CASE("a set of a parameter no controller drives is not reported",
          "[expr][lattices][set][controller]") {
    const std::string doc =
        absolute_controlled_q1("", "    - sets:\n"
                                   "        - q2>MagneticMultipoleP.Kn1L: 0.2\n");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    REQUIRE(close(one_param(lat.full_expanded, "q2", "MagneticMultipoleP", "Kn1L"),
                  0.2));
    REQUIRE(close(one_param(lat.full_expanded, "q1", "MagneticMultipoleP", "Kn1L"),
                  0.9));

    free_all(lat);
}

TEST_CASE("a name matching elements with different values is an error",
          "[expr][lattices][set][problems]") {
    // s:expressions: after branch expansion, an element name matching several
    // elements needs them all to have the same value of the parameter.
    const std::string line =
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.5\n"
        "        MagneticMultipoleP:\n"
        "          Kn1L: 0.1\n"
        "    - q2:\n"
        "        kind: Quadrupole\n"
        "        length: 0.5\n"
        "    - main:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
        std::string(BEGIN_ENTRY) +
        "          - q1\n"
        "          - q1\n"
        "          - q2\n";
    const std::string copy_q1 =
        "    - set:\n"
        "        parameter: q2>MagneticMultipoleP.Kn1L\n"
        "        value: 2*q1>MagneticMultipoleP.Kn1L\n";

    SECTION("the copies agree: the shared value is used") {
        struct lattices lat = expand_PALS_string(
            facility_file(line, "main", copy_q1).c_str(), nullptr);
        REQUIRE(joined(lat) == "");
        REQUIRE(close(one_param(lat.full_expanded, "q2", "MagneticMultipoleP",
                                "Kn1L"),
                      0.2));
        free_all(lat);
    }
    SECTION("the copies differ: an error naming the values") {
        struct lattices lat = expand_PALS_string(
            facility_file(line, "main",
                          "    - set:\n"
                          "        parameter: q1#2>MagneticMultipoleP.Kn1L\n"
                          "        value: 0.3\n" +
                              copy_q1)
                .c_str(),
            nullptr);
        REQUIRE(any_contains(problem_messages(lat),
                             "'q1>MagneticMultipoleP.Kn1L' matches 2 elements "
                             "of the expanded lattice that do not all have the "
                             "same value (0.1, 0.3)"));
        free_all(lat);
    }
    SECTION("a delayed expression evaluated at the end is checked too") {
        struct lattices lat = expand_PALS_string(
            facility_file(line, "main",
                          "    - variables:\n"
                          "        - v: expr(q1>MagneticMultipoleP.Kn1L)\n"
                          "    - set:\n"
                          "        parameter: q1#2>MagneticMultipoleP.Kn1L\n"
                          "        value: 0.3\n")
                .c_str(),
            nullptr);
        REQUIRE(any_contains(problem_messages(lat),
                             "do not all have the same value (0.1, 0.3)"));
        free_all(lat);
    }
    SECTION("before expansion the name means the definition") {
        struct lattices lat = expand_PALS_string(
            facility_file(line +
                              "    - set:\n"
                              "        parameter: q2>MagneticMultipoleP.Kn1L\n"
                              "        value: 3*q1>MagneticMultipoleP.Kn1L\n",
                          "main",
                          "    - set:\n"
                          "        parameter: q1#2>MagneticMultipoleP.Kn1L\n"
                          "        value: 0.3\n")
                .c_str(),
            nullptr);
        REQUIRE(joined(lat) == "");
        free_all(lat);
    }
}

TEST_CASE("a set whose target matches nothing is reported",
          "[expr][lattices][set][problems]") {
    const std::string doc =
        facility_file("    - set:\n"
                      "        parameter: nosuch>length\n"
                      "        value: 1.0\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY),
                      "main");

    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(any_contains(problem_messages(lat),
                         "set 'nosuch>length': target matches nothing defined "
                         "before it"));

    free_all(lat);
}

TEST_CASE("a post_expansion set gives each copy its own random error",
          "[expr][lattices][set]") {
    // top-level.md (s:facility): after expansion there are three `q1`, and the
    // set draws for each of them; before expansion it writes the one
    // definition, so all three would share a draw.
    auto doc = [](bool post) {
        const std::string set =
            "    - set:\n"
            "        parameter: q1>MagneticMultipoleP.Kn1L\n"
            "        value: PARAMETER * (1 + 1e-4*random_gauss())\n";
        return facility_file("    - q1:\n"
                             "        kind: Quadrupole\n"
                             "        length: 0.5\n"
                             "        MagneticMultipoleP:\n"
                             "          Kn1L: 0.375\n" +
                                 (post ? "" : set) +
                                 "    - main:\n"
                                 "        kind: BeamLine\n"
                                 "        line:\n" +
                                 std::string(BEGIN_ENTRY) +
                                 "          - q1:\n"
                                 "              repeat: 3\n",
                             "main", post ? set : "");
    };
    auto kn1l = [](const struct lattices& lat) {
        std::set<double> v;
        for (size_t i = 0; i < 3; ++i) {
            double k = nth_param(lat.full_expanded, "q1", i,
                                 "MagneticMultipoleP", "Kn1L");
            REQUIRE(std::fabs(k - 0.375) < 0.375 * 1e-4 * 10);
            v.insert(k);
        }
        return v;
    };

    struct lattices post = expand_PALS_string(doc(true).c_str(), nullptr);
    REQUIRE(joined(post) == "");
    std::set<double> drawn = kn1l(post);
    REQUIRE(drawn.size() == 3);

    // Not reproducible: expanding again is another sample.
    struct lattices again = expand_PALS_string(doc(true).c_str(), nullptr);
    REQUIRE(kn1l(again) != drawn);

    struct lattices pre = expand_PALS_string(doc(false).c_str(), nullptr);
    REQUIRE(joined(pre) == "");
    REQUIRE(kn1l(pre).size() == 1);

    free_all(post);
    free_all(again);
    free_all(pre);
}

TEST_CASE("malformed sets are reported", "[expr][lattices][set][problems]") {
    // A Quadrupole `q1` in a line, then one bad set per case.
    const std::string defs =
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.5\n"
        "    - ln:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
        std::string(BEGIN_ENTRY) +
        "          - q1\n";
    struct Case {
        const char* set;
        const char* message;
    };
    const Case cases[] = {
        {"    - set:\n"
         "        value: 0.3\n",
         "set: no `parameter` target"},
        {"    - set:\n"
         "        parameter: q1>length\n",
         "set 'q1>length': no `value`"},
        {"    - set:\n"
         "        parameter: q1\n"
         "        value: 0.3\n",
         "target names no element parameter"},
        {"    - set:\n"
         "        parameter: q1>length\n"
         "        value: 2 * nonesuch\n",
         "could not evaluate value: 2 * nonesuch"},
    };
    for (const Case& c : cases) {
        INFO(c.set);
        struct lattices lat =
            expand_PALS_string(facility_file(defs + c.set, "ln").c_str(), nullptr);
        INFO(joined(lat));
        REQUIRE(any_contains(problem_messages(lat), c.message));
        free_all(lat);
    }
}

// ------------------------------------------------------------
// random_seed (parameter-values-and-controllers.md, s:random.seed)
// ------------------------------------------------------------

namespace {

// Three `q1` with a random Kn1L error from a post_expansion set, a constant
// drawn in `facility`, and a girder drawing its offset. `fac_seed` and
// `post_seed` are `random_seed` lines put at the head of each list ("" for
// none).
std::string seeded_doc(const std::string& fac_seed,
                       const std::string& post_seed) {
    return facility_file(fac_seed +
                             "    - constants:\n"
                             "        - err: random()\n"
                             "    - q1:\n"
                             "        kind: Quadrupole\n"
                             "        length: 0.5 + 0.01*err\n"
                             "        MagneticMultipoleP:\n"
                             "          Kn1L: 0.375\n"
                             "    - main:\n"
                             "        kind: BeamLine\n"
                             "        line:\n" +
                             std::string(BEGIN_ENTRY) +
                             "          - q1:\n"
                             "              repeat: 3\n",
                         "main",
                         post_seed +
                             "    - set:\n"
                             "        parameter: q1>MagneticMultipoleP.Kn1L\n"
                             "        value: PARAMETER * (1 + "
                             "1e-4*random_gauss())\n") +
           "  girders:\n"
           "    g1:\n"
           "      kind: Girder\n"
           "      GirderP:\n"
           "        elements: q1\n"
           "      BodyShiftP:\n"
           "        x_offset: 1e-3*random_gauss()\n";
}

// Everything drawn in `doc`: the constant, the girder offset, then the three
// Kn1L.
std::vector<double> draws(const std::string& doc) {
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    std::vector<double> v;
    v.push_back(one_param(lat.full_expanded, "q1", nullptr, "length"));
    YAMLNodeId pals = get_child_by_key(lat.adjunct, get_root(lat.adjunct),
                                       "PALS");
    YAMLNodeId g = get_child_by_key(
        lat.adjunct, get_child_by_key(lat.adjunct, pals, "girders"), "g1");
    v.push_back(num_val(lat.adjunct,
                        get_child_by_key(lat.adjunct,
                                         get_child_by_key(lat.adjunct, g,
                                                          "BodyShiftP"),
                                         "x_offset")));
    for (size_t i = 0; i < 3; ++i)
        v.push_back(nth_param(lat.full_expanded, "q1", i, "MagneticMultipoleP",
                              "Kn1L"));
    free_all(lat);
    return v;
}

}  // namespace

TEST_CASE("a random_seed makes the draws reproducible",
          "[expr][lattices][set][random]") {
    const std::string seed7 = "    - random_seed: 7\n";
    std::vector<double> a = draws(seeded_doc(seed7, ""));
    // The same seed, the same draws: the constant, the girder, and the set.
    REQUIRE(draws(seeded_doc(seed7, "")) == a);
    // Another seed, other draws.
    std::vector<double> b = draws(seeded_doc("    - random_seed: 8\n", ""));
    for (size_t i = 0; i < a.size(); ++i) REQUIRE(a[i] != b[i]);
    // No seed, or a seed of zero: chosen by the system, so not reproducible.
    std::vector<double> none = draws(seeded_doc("", ""));
    REQUIRE(draws(seeded_doc("", "")) != none);
    std::vector<double> zero = draws(seeded_doc("    - random_seed: 0\n", ""));
    REQUIRE(draws(seeded_doc("    - random_seed: 0\n", "")) != zero);
    // One expansion's seed does not carry into the next.
    REQUIRE(draws(seeded_doc("", "")) != a);
}

TEST_CASE("a random_seed resets the sequence where it stands",
          "[expr][lattices][set][random]") {
    // A seed in post_expansion fixes what is drawn after it, whatever came
    // before: the facility draws vary, the set's do not.
    const std::string post = "    - random_seed: 5678\n";
    std::vector<double> a = draws(seeded_doc("", post));
    std::vector<double> b = draws(seeded_doc("", post));
    REQUIRE(a[0] != b[0]);
    REQUIRE(a[1] != b[1]);
    REQUIRE(std::vector<double>(a.begin() + 2, a.end()) ==
            std::vector<double>(b.begin() + 2, b.end()));

    // The same seed twice gives the same draw after each.
    const std::string doc =
        facility_file("    - random_seed: 42\n"
                      "    - constants:\n"
                      "        - r1: random()\n"
                      "    - random_seed: 42\n"
                      "    - constants:\n"
                      "        - r2: random()\n"
                      "    - d:\n"
                      "        kind: Drift\n"
                      "        length: r1\n"
                      "    - d2:\n"
                      "        kind: Drift\n"
                      "        length: r2\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                      std::string(BEGIN_ENTRY) + "          - d\n          - d2\n",
                      "main");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(joined(lat) == "");
    double r1 = one_param(lat.full_expanded, "d", nullptr, "length");
    REQUIRE(r1 > 0.0);
    REQUIRE(one_param(lat.full_expanded, "d2", nullptr, "length") == r1);
    // The statement stays in the adjunct, as written.
    YAMLNodeId rs = facility_param(lat.adjunct, "random_seed");
    REQUIRE(val_eq(lat.adjunct, rs, "42"));
    free_all(lat);
}

TEST_CASE("a post_expansion constant draws after the seed before it",
          "[expr][lattices][set][random]") {
    // The post_expansion list is walked in order like facility: its constant
    // is drawn where it stands, after its seed, and the set reading it sees
    // that draw.
    const std::string doc = facility_file(
        "    - d:\n"
        "        kind: Drift\n"
        "        length: 1 + 0.1*random()\n"
        "    - main:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
            std::string(BEGIN_ENTRY) + "          - d\n",
        "main",
        "    - random_seed: 99\n"
        "    - constants:\n"
        "        - dl: random()\n"
        "    - set:\n"
        "        parameter: d>length\n"
        "        value: 2 + dl\n");
    auto run = [&](double& dl) {
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        REQUIRE(joined(lat) == "");
        YAMLNodeId pals = get_child_by_key(lat.adjunct, get_root(lat.adjunct),
                                           "PALS");
        YAMLNodeId post = get_child_by_key(lat.adjunct, pals, "post_expansion");
        YAMLNodeId consts =
            get_child_by_key(lat.adjunct, get_child_by_index(lat.adjunct, post, 1),
                             "constants");
        dl = num_val(lat.adjunct, compact_def(lat.adjunct, consts, "dl"));
        double len = one_param(lat.full_expanded, "d", nullptr, "length");
        free_all(lat);
        return len;
    };
    double dl1 = 0, dl2 = 0;
    double len1 = run(dl1);
    REQUIRE(len1 == 2 + dl1);
    REQUIRE(run(dl2) == len1);
    REQUIRE(dl2 == dl1);
}

TEST_CASE("a random_seed must be an integer",
          "[expr][lattices][set][random][problems]") {
    for (const char* bad : {"1.5", "abc", "2*3", "99999999999999999999"}) {
        const std::string doc =
            facility_file(std::string("    - random_seed: ") + bad + "\n"
                          "    - d:\n"
                          "        kind: Drift\n"
                          "        length: 1\n"
                          "    - main:\n"
                          "        kind: BeamLine\n"
                          "        line:\n" +
                              std::string(BEGIN_ENTRY) + "          - d\n",
                          "main");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        REQUIRE(joined(lat) == std::string("facility: random_seed must be an "
                                           "integer, got '") +
                                   bad + "'; ");
        free_all(lat);
    }
}

namespace {

// The `PALS: random_seeds` list of the adjunct, as (seed, at, statement)
// strings; empty when there is none.
std::vector<std::string> recorded_seeds(const struct lattices& lat,
                                        std::vector<std::string>* seeds = nullptr) {
    std::vector<std::string> out;
    YAMLNodeId pals = get_child_by_key(lat.adjunct, get_root(lat.adjunct),
                                       "PALS");
    YAMLNodeId list = get_child_by_key(lat.adjunct, pals, "random_seeds");
    if (list == YAML_NULL_ID) return out;
    for (size_t i = 0; i < get_size(lat.adjunct, list); ++i) {
        YAMLNodeId r = get_child_by_index(lat.adjunct, list, i);
        auto str = [&](const char* k) -> std::string {
            YAMLNodeId n = get_child_by_key(lat.adjunct, r, k);
            if (n == YAML_NULL_ID) return "-";
            char* v = as_string(lat.adjunct, n);
            std::string s = v ? v : "";
            yaml_free_string(v);
            return s;
        };
        if (seeds) seeds->push_back(str("seed"));
        out.push_back(str("at") + " " + str("statement"));
    }
    return out;
}

}  // namespace

TEST_CASE("the seeds the system chose are recorded in the adjunct",
          "[expr][lattices][set][random]") {
    // No random_seed: the start seed is recorded, and putting it at the head
    // of `facility` repeats the run.
    std::vector<std::string> seeds;
    std::string doc = seeded_doc("", "");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(recorded_seeds(lat, &seeds) == std::vector<std::string>{"start -"});
    free_all(lat);
    std::vector<double> first = draws(doc);  // another run, another seed
    seeds.clear();
    lat = expand_PALS_string(doc.c_str(), nullptr);
    recorded_seeds(lat, &seeds);
    std::vector<double> want;
    want.push_back(one_param(lat.full_expanded, "q1", nullptr, "length"));
    free_all(lat);
    std::vector<double> again =
        draws(seeded_doc("    - random_seed: " + seeds[0] + "\n", ""));
    REQUIRE(again[0] == want[0]);
    REQUIRE(again[0] != first[0]);

    // A zero seed in post_expansion: that one is recorded, by statement, and
    // the start seed only if anything was drawn under it. Giving the recorded
    // seed back repeats the post_expansion draws.
    seeds.clear();
    doc = seeded_doc("    - random_seed: 3\n",
                     "    - random_seed: 9\n    - random_seed: 0\n");
    lat = expand_PALS_string(doc.c_str(), nullptr);
    REQUIRE(recorded_seeds(lat, &seeds) ==
            std::vector<std::string>{"post_expansion 1"});
    std::vector<double> kn;
    for (size_t i = 0; i < 3; ++i)
        kn.push_back(nth_param(lat.full_expanded, "q1", i, "MagneticMultipoleP",
                               "Kn1L"));
    free_all(lat);
    std::vector<double> repeat = draws(seeded_doc(
        "    - random_seed: 3\n",
        "    - random_seed: 9\n    - random_seed: " + seeds[0] + "\n"));
    REQUIRE(std::vector<double>(repeat.begin() + 2, repeat.end()) == kn);

    // Nothing drawn, nothing recorded.
    const std::string plain =
        facility_file("    - d:\n"
                      "        kind: Drift\n"
                      "        length: 1\n"
                      "    - main:\n"
                      "        kind: BeamLine\n"
                      "        line:\n" +
                          std::string(BEGIN_ENTRY) + "          - d\n",
                      "main");
    lat = expand_PALS_string(plain.c_str(), nullptr);
    REQUIRE(recorded_seeds(lat).empty());
    free_all(lat);
}

namespace {

// absolute_controlled_q1 with ps1 made RELATIVE.
std::string relative_controlled_q1(const std::string& facility_extra) {
    std::string doc = absolute_controlled_q1(facility_extra);
    const std::string kind = "        kind: Controller\n";
    doc.replace(doc.find(kind), kind.size(),
                kind + "        control_type: RELATIVE\n");
    return doc;
}

}  // namespace

TEST_CASE("an immediate expression may not use an ABSOLUTE-controlled "
          "parameter",
          "[expr][lattices][controller][problems]") {
    // s:controller: the controller sets q1's Kn1L only at the end of
    // expansion, so the walk would read a value the lattice does not end with.
    SECTION("directly") {
        const std::string doc = absolute_controlled_q1(
            "    - variables: [{x: 2*q1>MagneticMultipoleP.Kn1L}]\n");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        std::vector<std::string> msgs = problem_messages(lat);
        REQUIRE(msgs.size() == 1);
        REQUIRE(any_contains(msgs, "an immediate expression uses "
                                   "'q1>MagneticMultipoleP.Kn1L', which is "
                                   "controlled by an ABSOLUTE controller"));
        free_all(lat);
    }
    SECTION("through a deferred variable it evaluates") {
        const std::string doc = absolute_controlled_q1(
            "    - variables:\n"
            "        - w: expr(q1>MagneticMultipoleP.Kn1L)\n"
            "        - x: 2*w\n");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        std::vector<std::string> msgs = problem_messages(lat);
        REQUIRE(msgs.size() == 1);
        REQUIRE(any_contains(msgs, "'2*w': an immediate expression uses "
                                   "'q1>MagneticMultipoleP.Kn1L'"));
        free_all(lat);
    }
    SECTION("a member of its family") {
        const std::string doc = absolute_controlled_q1(
            "    - variables: [{x: 2*q1>MagneticMultipoleP.Kn1}]\n");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        REQUIRE(any_contains(problem_messages(lat),
                             "uses 'q1>MagneticMultipoleP.Kn1', which is "
                             "interdependent with "
                             "'q1>MagneticMultipoleP.Kn1L', which is "
                             "controlled by an ABSOLUTE controller"));
        free_all(lat);
    }
    SECTION("in a facility set value") {
        const std::string doc = absolute_controlled_q1(
            "    - set:\n"
            "        parameter: q2>MagneticMultipoleP.Kn1L\n"
            "        value: q1>MagneticMultipoleP.Kn1L\n");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        std::vector<std::string> msgs = problem_messages(lat);
        REQUIRE(msgs.size() == 1);
        REQUIRE(any_contains(msgs, "uses 'q1>MagneticMultipoleP.Kn1L', which "
                                   "is controlled by an ABSOLUTE controller"));
        free_all(lat);
    }
    SECTION("in a post_expansion set value") {
        const std::string doc = absolute_controlled_q1(
            "", "    - set:\n"
                "        parameter: q2>MagneticMultipoleP.Kn1L\n"
                "        value: 2*q1>MagneticMultipoleP.Kn1L\n");
        struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
        std::vector<std::string> msgs = problem_messages(lat);
        REQUIRE(msgs.size() == 1);
        REQUIRE(any_contains(msgs, "uses 'q1>MagneticMultipoleP.Kn1L', which "
                                   "is controlled by an ABSOLUTE controller"));
        free_all(lat);
    }
}

TEST_CASE("a deferred expression evaluated at the end sees the controlled "
          "value",
          "[expr][lattices][controller]") {
    // Not an error: evaluated after the controllers, it reads what they set.
    const std::string doc = absolute_controlled_q1(
        "    - variables: [{y: expr(2*q1>MagneticMultipoleP.Kn1L)}]\n"
        "    - set:\n"
        "        parameter: q2>MagneticMultipoleP.Kn1L\n"
        "        value: expr(y)\n");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    INFO(joined(lat));
    REQUIRE(lat.problems.count == 0);
    REQUIRE(close(one_param(lat.full_expanded, "q2", "MagneticMultipoleP",
                            "Kn1L"),
                  1.8));
    free_all(lat);
}

TEST_CASE("an immediate expression may use a RELATIVE-controlled parameter",
          "[expr][lattices][controller]") {
    // A RELATIVE controller changes nothing during expansion.
    const std::string doc = relative_controlled_q1(
        "    - variables: [{x: 2*q1>MagneticMultipoleP.Kn1L}]\n"
        "    - set:\n"
        "        parameter: q2>MagneticMultipoleP.Kn1L\n"
        "        value: x\n");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    INFO(joined(lat));
    REQUIRE(lat.problems.count == 0);
    REQUIRE(close(one_param(lat.full_expanded, "q2", "MagneticMultipoleP",
                            "Kn1L"),
                  0.2));
    free_all(lat);
}

TEST_CASE("an initial value may not use an ABSOLUTE-driven controller "
          "variable",
          "[controller][problems]") {
    // `k` would read the initial value of `cur`, which `top` replaces.
    const std::string doc = absolute_controlled_q1(
        "    - ps2:\n"
        "        kind: Controller\n"
        "        variables: [{cur: 0.1}, {k: 2*cur}]\n"
        "        controls:\n"
        "          - parameter: q2>MagneticMultipoleP.Kn1L\n"
        "            expression: cur + k\n"
        "    - top:\n"
        "        kind: Controller\n"
        "        controls:\n"
        "          - parameter: ps2>cur\n"
        "            expression: 0.3\n");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    std::vector<std::string> msgs = problem_messages(lat);
    INFO(joined(lat));
    REQUIRE(msgs.size() == 1);
    REQUIRE(any_contains(msgs, "controller 'ps2' variable 'k': its initial "
                               "value uses 'ps2>cur', which is controlled by "
                               "an ABSOLUTE controller"));
    free_all(lat);
}

TEST_CASE("a deferred set value matches SELF at each evaluation",
          "[expr][lattices][set]") {
    // s:set: `SELF` is the element holding the expression, matched each time
    // it is evaluated -- so each copy in the expanded lattice uses its own
    // length, and a later change of the length is followed.
    const std::string doc = facility_file(
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.5\n"
        "    - set:\n"
        "        parameter: q1>MagneticMultipoleP.Kn1L\n"
        "        value: expr(2*SELF>length)\n"
        "    - main:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
            std::string(BEGIN_ENTRY) +
            "          - q1\n"
            "          - q1:\n"
            "              length: 0.25\n",
        "main",
        "    - set:\n"
        "        parameter: q1>length\n"
        "        value: PARAMETER + 0.25\n");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    INFO(joined(lat));
    REQUIRE(lat.problems.count == 0);
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 0, "MagneticMultipoleP",
                            "Kn1L"),
                  1.5));  // 2 * (0.5 + 0.25)
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 1, "MagneticMultipoleP",
                            "Kn1L"),
                  1.0));  // 2 * (0.25 + 0.25)
    free_all(lat);
}

TEST_CASE("SELF in an element parameter names the element holding it",
          "[expr][lattices]") {
    // s:expressions: immediate and deferred alike. The deferred value is
    // matched at each evaluation, so the second copy, given its own length in
    // the line, uses that; the immediate one was evaluated on the definition.
    const std::string doc = facility_file(
        "    - q1:\n"
        "        kind: Quadrupole\n"
        "        length: 0.4\n"
        "        MagneticMultipoleP:\n"
        "          Kn1L: expr(0.3 * SELF>length)\n"
        "          Ks1L: 0.5 * SELF>length\n"
        "    - main:\n"
        "        kind: BeamLine\n"
        "        line:\n" +
            std::string(BEGIN_ENTRY) +
            "          - q1\n"
            "          - q1:\n"
            "              length: 0.2\n",
        "main");
    struct lattices lat = expand_PALS_string(doc.c_str(), nullptr);
    INFO(joined(lat));
    REQUIRE(lat.problems.count == 0);
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 0, "MagneticMultipoleP",
                            "Kn1L"),
                  0.12));
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 1, "MagneticMultipoleP",
                            "Kn1L"),
                  0.06));
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 0, "MagneticMultipoleP",
                            "Ks1L"),
                  0.2));
    REQUIRE(close(nth_param(lat.full_expanded, "q1", 1, "MagneticMultipoleP",
                            "Ks1L"),
                  0.2));
    free_all(lat);
}
