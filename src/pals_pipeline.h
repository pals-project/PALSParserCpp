#ifndef PALS_PIPELINE_H
#define PALS_PIPELINE_H

// The stages of the PALS expansion pipeline, and what each one hands the next.
// parse_and_expand_PALS (pals_expand.cpp) builds the five trees as a
// derivation chain:
//
//   original --(pals_combine.cpp: splice includes, merge loads)--> combined
//   combined --(work tree)--> expanded, full_expanded, adjunct
//
// and the work tree in the middle is taken through, in order:
//
//   1. pals_evaluate.cpp    check the constants and variables
//   2. pals_sets.cpp        walk `facility`: inherits, immediate expressions
//                           (and, lazily, the deferred ones they need),
//                           pre-expansion sets
//   3. pals_structure.cpp   expand the root lattice: substitution, repeats,
//                           sub-lines, inherits, forks, multipass
//   4. pals_evaluate.cpp    evaluate every expression; apply the controllers
//   5. pals_bookkeeper.cpp  walk each branch: reference, floor, s-position,
//                           dependent parameters; match the girders to what
//                           they support (first time only) and place them
//   6. pals_sets.cpp        `post_expansion` sets, then 4 and 5 again
//   7. pals_bookkeeper.cpp  record what each Fork connected to
//
// Each stage keeps its own helpers file-local; only what another stage calls is
// declared here. The tree helpers they all use are in pals_tree.h. Not part of
// the public C API declared in PALSParserCpp.h.

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <ryml.hpp>

#include "PALSParserCpp.h"
#include "pals_expression.h"
#include "pals_problem.h"
#include "pals_tree.h"

struct ParsedData;

namespace pals {

// ------------------------------------------------------------
// pals_combine.cpp: the `original` and `combined` trees
// ------------------------------------------------------------

// Collapse "." and "x/.." segments and repeated separators, lexically. Every
// file is keyed in `original` by its folded path.
std::string fold_path(const std::string& p);

// The `original` tree: every file the document is built from -- the top-level
// file and everything it reaches by `include` or `load`, at any depth -- keyed
// by its resolved path. `src` is the parsed top-level document (null if it
// could not be read or parsed) and is freed here; `filename` is the path it is
// keyed by. A top-level parse failure sets `parse_error` and returns an empty
// MAP.
YAMLTreeHandle make_original(ParsedData* src, const std::string& filename,
                             std::string& parse_error);

// The `combined` tree: the top-level file with every include spliced in and
// every `load`ed file merged, with provenance back into `original`.
YAMLTreeHandle make_combined_from_original(ParsedData* orig,
                                           const std::string& filename,
                                           ProblemList& problems);

// ------------------------------------------------------------
// pals_structure.cpp: structural expansion of the root lattice
// ------------------------------------------------------------

// The node an `inherit` names (lattice-element-parameters.md, s:inherit.params;
// lattice-elements.md): an element or a named parameter group (`ap1`), or a
// parameter group of an element (`q1>ApertureP`). ryml::NONE if not defined.
size_t inherit_source(const ryml::Tree& t,
                      const std::map<std::string, size_t>& emap,
                      const std::string& name);

// The lattice to expand: the one called `name` when it is given; otherwise the
// one the last `use` statement names; otherwise the last one in the file.
// ryml::NONE when there is none.
size_t find_lattice(const ryml::Tree& t, const std::string& name);

// Expand the lattice `lat_node` in place: bare names become the definitions
// they name, `repeat`s are unrolled, sub-lines spliced into the lines holding
// them, `inherit`s copied in and Forks given their branches. Then every branch
// is tidied (no `kind: BeamLine`, no Placeholders), checked for emptiness, and
// numbered for multipass. `emap` maps each definition name to its node.
void expand_lattice(ryml::Tree& t, size_t lat_node,
                    std::map<std::string, size_t>& emap, Provenance& prov,
                    ProblemList& problems);

// ------------------------------------------------------------
// pals_evaluate.cpp: expressions, constants/variables, controllers
// ------------------------------------------------------------

// What an expression is evaluated against: a resolver for user constants,
// variables and element-parameter references, and the species-name lookup that
// lets a particle-data function take a symbol.
//
// `rejected`, when set, says which value nodes hold an expression that may not
// be evaluated because it names something defined later (see
// check_forward_references). Nothing that reads such a value evaluates either.
// `reject`, when set, adds a value node to those `rejected` reports.
using NodeTest = std::function<bool(size_t)>;
using NodeMark = std::function<void(size_t)>;

// Where the walk of the `facility` or `post_expansion` list stands
// (lattice-construction.md, s:lattice.expand). Deferred expressions are
// evaluated lazily: only when a value the walk evaluates needs one, and then
// against the document as it stands at that point of the walk. So while `at`
// is set -- the value node being evaluated -- a constant, variable or element
// parameter defined later than `at`, in a list holding both, is not yet
// defined, however it is reached: the resolver fails on it and names it in
// `hidden`. `at` is ryml::NONE outside the walks, where everything is defined.
//
// `user`, when set, names the immediate expression being evaluated: each
// element parameter the resolver reaches for it, directly or through the
// deferred expressions it evaluates, is logged (log_immediate_use), so a use
// of a parameter an ABSOLUTE controller controls can be reported once the
// controllers are known.
struct WalkPoint {
    size_t at = ryml::NONE;
    std::string hidden;  // the first name found not yet defined
    std::string user;
    // The element holding the value being evaluated: what `SELF` names in a
    // deferred `set` value stored on it (s:set). ryml::NONE when the value is
    // not an element parameter.
    size_t holder = ryml::NONE;
    void move_to(size_t node) {
        at = node;
        hidden.clear();
        user.clear();
    }
};

// The element a parameter value node belongs to: the keyed map that is an
// entry of a list (a facility definition, or an element of a line), reached
// from `node` through maps only. ryml::NONE when there is none.
size_t holding_element(const ryml::Tree& t, size_t node);

// An element parameter (`element>group. ... .param`) an immediate expression
// used, and the expression that used it, for the report.
struct ImmediateUse {
    std::string element;
    std::string path;  // dotted
    std::string user;
};

// The uses logged since the last clear_immediate_uses(), for this thread.
// Expansion clears the log before the `facility` walk.
void log_immediate_use(const std::string& ref, const std::string& user);
void clear_immediate_uses();
const std::vector<ImmediateUse>& immediate_uses();

struct EvalContext {
    SymbolLookup resolve;
    SpeciesLookup species;
    NodeTest rejected;
    NodeMark reject;
    std::shared_ptr<WalkPoint> walk = std::make_shared<WalkPoint>();
    // Outside the walks, the value each deferred element parameter has been
    // evaluated to, by value node. A reference to an element parameter gives
    // the value that parameter has (s:random.seed): the parameter and every
    // reference to it share one evaluation, whichever comes first.
    std::shared_ptr<std::map<size_t, double>> settled =
        std::make_shared<std::map<size_t, double>>();
    bool rejects(size_t node) const { return rejected && rejected(node); }
    void mark_rejected(size_t node) const {
        if (reject) reject(node);
    }
};

// Whether `target` comes after `node` in a list holding both: their nearest
// common ancestor is a sequence, and `target`'s branch of it is the later one.
// The keys of one map have no order, so two parameters of an element, or a
// `facility` entry and a `post_expansion` one, are never later than each other.
bool later_in_list(const ryml::Tree& t, size_t target, size_t node);

// Build the evaluation context for `t`. Once the lattice `lat_node` is expanded
// an unqualified element name means an element of it, so its elements win over
// the facility definitions. The tables the context reads are held by
// shared_ptr, so it stays usable after this returns -- `set` commands need a
// context per command, since each one runs against a tree the previous ones
// have written to.
//
// Given a tree it may write to, the context writes each constant or variable
// it evaluates back over the definition as a number, so a definition is drawn
// once however many contexts reach it: a random() in one gives every reference
// the same value. The const overload only reads.
EvalContext make_expression_context(const ryml::Tree& t,
                                    size_t lat_node = ryml::NONE,
                                    const NodeTest& rejected = NodeTest());
EvalContext make_expression_context(ryml::Tree& t,
                                    size_t lat_node = ryml::NONE,
                                    const NodeTest& rejected = NodeTest());

// A delayed (`expr(...)`) value substitute_values replaced with a number: the
// node, its key, the text it held, and the number written over it. Kept so the
// delayed expressions can be evaluated again once `post_expansion` has run
// (s:lattice.expand: "Evaluate the delayed expressions"). The key and number
// are what tell, later, that the node still holds this value and was neither
// removed nor written since.
struct DelayedValue {
    size_t node = ryml::NONE;
    std::string key;
    std::string text;     // the `expr(...)` source
    std::string written;  // the number substitute_values wrote
};

// How substitute_values treats a subtree.
struct SubstituteMode {
    // Evaluate only immediate expressions, leaving `expr(...)` values as text,
    // and keep quiet about what does not evaluate: the `facility` pass, which
    // evaluates what it can in list order and leaves the rest to the pass after
    // expansion.
    bool immediate_only = false;
    // Where to record the delayed values replaced, if anywhere.
    std::vector<DelayedValue>* delayed = nullptr;
    // A subtree to leave alone: the `post_expansion` list, on the evaluation
    // before it runs, since its definitions are evaluated in its own order.
    size_t skip = ryml::NONE;
};

// True if `node` is a map defining a `kind: Controller` element.
bool is_controller(const ryml::Tree& t, size_t node);

// Replace every evaluable scalar value in the subtree with its numeric value.
// Controller and `set` subtrees are skipped: their expressions are evaluated
// against a scope of their own, by the controller pass and execute_set. A value
// that looks like an expression but cannot be evaluated is recorded in
// `problems`.
void substitute_values(ryml::Tree& t, size_t node, const EvalContext& ctx,
                       ProblemList& problems,
                       const SubstituteMode& mode = SubstituteMode());

// The family `key` belongs to within `group` -- the parameters computed from
// one another, so that writing one leaves the rest stale -- including `key`
// itself; empty for a parameter that stands alone.
std::set<std::string> linked_family(const std::string& group,
                                    const std::string& key);

// Drop the rest of the family of the parameter `path` names on `ele`, so the
// bookkeeper derives them again from the value just written.
void nullify_family(ryml::Tree& t, size_t ele,
                    const std::vector<std::string>& path, Provenance& prov);

// The identifiers appearing in an expression: maximal runs of name characters
// that do not start with a digit.
std::vector<std::string> expression_identifiers(const std::string& s);

// Check the constants and variables (parameter-values-and-controllers.md,
// s:constants): where they are defined, that a name defined more than once is
// given the same value each time, and that no definition depends on itself.
void check_definitions(const ryml::Tree& t, ProblemList& problems);

// Report each immediate expression of the `facility` and `post_expansion` lists
// that names a constant, variable or element parameter defined later in the
// list (s:expressions): a forward reference is an error. Returns the `combined`
// nodes (through `prov`) of the values holding one. They are to be left as
// text, wherever expansion copies them. Call it before the lists are walked.
std::set<size_t> check_forward_references(const ryml::Tree& t,
                                          const Provenance& prov,
                                          ProblemList& problems);

// Evaluate all expressions in the (already expanded) tree in place, and apply
// the controllers to `lat_node`. `delayed`, when given, receives the delayed
// values replaced; `drivers`, the controllers driving each parameter. `skip`,
// when given, is a subtree whose values are left for later.
void evaluate_expressions(
    ryml::Tree& t, size_t lat_node, Provenance& prov, ProblemList& problems,
    const NodeTest& rejected,
    std::vector<DelayedValue>* delayed = nullptr,
    std::map<size_t, std::vector<size_t>>* drivers = nullptr,
    size_t skip = ryml::NONE);

// pals_controllers.cpp: evaluate the controllers, from the top of their
// hierarchy down, against the global symbols `global`, and apply the ABSOLUTE
// ones to the parameters they drive in the lattice `lat_node` (ryml::NONE
// evaluates without applying). Each control `expression` keeps its text, and
// the number it gives is written beside it as `value`. Called by
// evaluate_expressions.
void evaluate_controllers(ryml::Tree& t, size_t lat_node,
                          const EvalContext& global, Provenance& prov,
                          ProblemList& problems,
                          std::map<size_t, std::vector<size_t>>* drivers);

// Put back the `expr(...)` text of the delayed values the first evaluation
// replaced, except those at `written` or no longer holding the number written
// over them. Returns the values put back.
std::vector<DelayedValue> restore_delayed(ryml::Tree& t,
                                          const std::vector<DelayedValue>& d,
                                          const std::set<size_t>& written);

// A delayed element parameter that came out different the second time is a new
// statement of its quantity: nullify the family members derived from the old.
void refresh_changed_delayed(ryml::Tree& t,
                             const std::vector<DelayedValue>& back,
                             Provenance& prov);

// ------------------------------------------------------------
// pals_sets.cpp: the `facility` and `post_expansion` lists
// ------------------------------------------------------------

// Everything a `set` needs to know about where it is writing: the element, the
// path to the parameter, the parameter key, and the group name for the family
// lookup.
struct SetTarget {
    size_t ele = ryml::NONE;
    std::vector<std::string> path;
    std::string group;  // "" for an ungrouped parameter such as `length`
    std::string key;
};

// Walk the `facility` list in order (s:lattice.expand), resolving each
// definition's inherits and immediate expressions as it is reached and running
// each `set` against the definitions before it and the girders.
//
// An immediate expression that, through the deferred expressions it uses,
// needs something not yet defined is reported, and given to `reject`.
void run_facility_list(ryml::Tree& t, const std::vector<size_t>& entries,
                       Provenance& prov, ProblemList& problems,
                       const NodeTest& rejected, const NodeMark& reject);

// The `combined` node of every `set` value in the `facility` and
// `post_expansion` lists, mapped to that set's `parameter` target. A parameter a
// set wrote is linked to its set's value (link_to_writer), and an expanded copy
// keeps its definition's link, so a parameter whose provenance is a key here
// was written by a set.
std::map<size_t, std::string> set_value_sources(const ryml::Tree& t,
                                                const Provenance& prov);

// Walk the `post_expansion` list in order: each definition's immediate
// expressions are evaluated as it is reached, each `random_seed` resets the
// random number sequence, and each `set` runs against the expanded lattice
// and the girders. `written`, when given, collects one target per
// parameter written. `reject` as for run_facility_list.
void run_post_expansion_sets(ryml::Tree& t, size_t lat_node,
                             const std::vector<size_t>& entries,
                             Provenance& prov, ProblemList& problems,
                             const NodeTest& rejected, const NodeMark& reject,
                             std::vector<SetTarget>* written = nullptr);

// ------------------------------------------------------------
// pals_bookkeeper.cpp: the per-branch walk
// ------------------------------------------------------------

// What each Girder supports (lattice-construction.md, s:lattice.expand): the
// girders are matched to the elements they support once, after the first
// bookkeeping pass and before the `post_expansion` list runs, and the match
// then stands -- a later pass places the girders again, with any new
// `BodyShiftP` or `CoordinateSetP`, but does not match them again.
struct GirderSupport {
    bool matched = false;
    std::map<size_t, size_t> by;  // lattice element or girder -> its girder
};

// Walk every branch of the expanded lattice element by element, filling in the
// reference parameters, floor placement, s-position, element index and
// dependent parameters, capping each branch with a `branch_end`; then match
// the girders if `girders` is not yet matched, place them, and fill in every
// element's ShiftedFloorP.
void run_element_bookkeeper(ryml::Tree& t, size_t lat_node,
                            GirderSupport& girders, ProblemList& problems);

// Write `ForkP.forked_to` on every Fork and `ForkFromP` on its destination.
void link_fork_connections(ryml::Tree& t, size_t lat_node);

}  // namespace pals

#endif  // PALS_PIPELINE_H
