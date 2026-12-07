include(CTest)
add_executable(tests
  test_yaml_api.cpp
  test_expansion.cpp
  test_correspondence.cpp
  test_key_order.cpp
  test_matching.cpp
  test_parameters.cpp
  test_expressions.cpp
  test_multipass.cpp
  test_controllers.cpp
  test_sets.cpp
  test_bookkeeper.cpp
  test_expanded_minus_dependent.cpp
  test_check.cpp
  test_problems.cpp
  test_load.cpp
  test_floor.cpp
  test_placement.cpp
  test_evaluation_order.cpp
  test_version.cpp
  # pals_floor.cpp carries hidden visibility in the shared library, so its
  # geometry symbols are compiled directly into the tests for test_floor.cpp.
  ../src/pals_floor.cpp
)

target_link_libraries(tests
  PRIVATE
  PALSParserCpp
  Catch2::Catch2WithMain
)

# What pals_parser_cpp_version() must return: the project version, set in the
# top-level CMakeLists.txt.
target_compile_definitions(tests PRIVATE
  PALS_PARSER_CPP_EXPECTED_VERSION="${PALSParserCpp_VERSION}")

include(Catch)
catch_discover_tests(tests)
target_compile_features(tests PRIVATE cxx_std_17)

# Checks the standard example lattices from pals-project/pals/examples against
# this implementation via the public C API.
# Not a ctest test: the standard_examples GitHub workflow runs it against a
# checkout of the standard pinned to the commit named in
# tests/standard_examples_git_reference.txt. To run it locally against a
# checkout of https://github.com/pals-project/pals, from the repository root:
#   cmake --build build --target validate_standard_examples
#   build/tests/validate_standard_examples \
#     --root <path-to-pals>/examples \
#     --manifest tests/standard_examples_manifest.txt
add_executable(validate_standard_examples validate_standard_examples.cpp)
target_link_libraries(validate_standard_examples PRIVATE PALSParserCpp)
target_compile_features(validate_standard_examples PRIVATE cxx_std_17)

# The print_lattices example, run on test lattices, so that the example itself
# keeps working. Paths are absolute, so the run does not depend on the working
# directory. Each run must print all five trees, none of them missing, and
# exit with status 0. (Some of these lattices are not complete, so expansion
# reports problems on them; that is the input, not the example, and is not
# checked here.) The output is checked by one test and the exit status by
# another, because a PASS_REGULAR_EXPRESSION test ignores the exit status.
if(TARGET print_lattices)
  set(PRINT_LATTICES_ALL_FIVE
    "Printing original lattice =+\n[^(].*Printing combined lattice =+\n[^(].*Printing expanded lattice =+\n[^(].*Printing full expanded lattice =+\n[^(].*Printing adjunct =+\n[^(]")
  foreach(lattice ex.pals.yaml include.pals.yaml load_expand/joiner.pals.yaml)
    string(MAKE_C_IDENTIFIER "${lattice}" test_suffix)
    add_test(NAME print_lattices_${test_suffix}
             COMMAND print_lattices "${CMAKE_CURRENT_SOURCE_DIR}/lattices/${lattice}")
    set_tests_properties(print_lattices_${test_suffix} PROPERTIES
      PASS_REGULAR_EXPRESSION "${PRINT_LATTICES_ALL_FIVE}")
    add_test(NAME print_lattices_${test_suffix}_exit_status
             COMMAND print_lattices "${CMAKE_CURRENT_SOURCE_DIR}/lattices/${lattice}")
  endforeach()

  # A file that cannot be read: reported, not a crash, and a non-zero exit.
  add_test(NAME print_lattices_missing_file
           COMMAND print_lattices "${CMAKE_CURRENT_SOURCE_DIR}/lattices/no_such_file.pals.yaml")
  set_tests_properties(print_lattices_missing_file PROPERTIES WILL_FAIL TRUE)
  add_test(NAME print_lattices_missing_file_reported
           COMMAND print_lattices "${CMAKE_CURRENT_SOURCE_DIR}/lattices/no_such_file.pals.yaml")
  set_tests_properties(print_lattices_missing_file_reported PROPERTIES
    PASS_REGULAR_EXPRESSION "Error: could not .*Printing adjunct =+\n\\(none\\)")
endif()
