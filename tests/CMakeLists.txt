# Runners below write workspace and log files through FileHandler. Each gets a
# fresh root under the build tree so the checkout's agent_workspace/ and logs/
# are never touched. ISOLATED_PROJECT_ROOT also moves the project root and
# working directory there, for runners that resolve corpus paths as
# agent_workspace/... relative to the project root; SEED_DOCS <dir> copies a
# corpus directory into the isolated agent_workspace/docs for them.
set(THOTH_TEST_ISOLATION_DIR ${CMAKE_BINARY_DIR}/test_isolation)
function(thoth_isolate_test test_name)
    cmake_parse_arguments(ISO "ISOLATED_PROJECT_ROOT" "SEED_DOCS" "" ${ARGN})
    set(root ${THOTH_TEST_ISOLATION_DIR}/${test_name})
    set(reset_args
        -DBUILD_DIR=${CMAKE_BINARY_DIR}
        -DISOLATION_PARENT=${THOTH_TEST_ISOLATION_DIR}
        -DISOLATION_ROOT=${root}
    )
    if(ISO_SEED_DOCS)
        list(APPEND reset_args -DSEED_DOCS_FROM=${ISO_SEED_DOCS})
    endif()
    add_test(NAME ${test_name}-isolation-reset
        COMMAND ${CMAKE_COMMAND} ${reset_args}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/test_isolation_reset.cmake)
    set_tests_properties(${test_name}-isolation-reset PROPERTIES
        FIXTURES_SETUP ${test_name}-isolation
        LABELS "isolation"
    )
    set(project_root ${CMAKE_SOURCE_DIR})
    if(ISO_ISOLATED_PROJECT_ROOT)
        set(project_root ${root})
        set_tests_properties(${test_name} PROPERTIES WORKING_DIRECTORY ${root})
    endif()
    set_property(TEST ${test_name} APPEND PROPERTY FIXTURES_REQUIRED ${test_name}-isolation)
    set_property(TEST ${test_name} APPEND PROPERTY ENVIRONMENT
        "THOTH_PROJECT_ROOT=${project_root}"
        "THOTH_WORKSPACE_PATH=${root}/agent_workspace"
        "THOTH_LOGS_PATH=${root}/logs"
    )
endfunction()

add_executable(run_test_suite run_test_suite.cpp)
target_include_directories(run_test_suite PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
)
target_link_libraries(run_test_suite PRIVATE basic_agent)

add_test(NAME test-suite-dev COMMAND run_test_suite --dev)
set_tests_properties(test-suite-dev PROPERTIES
    LABELS "pr;fast;cognitive"
    TIMEOUT 180
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(test-suite-dev)

# Core unit tests — no wxWidgets; always built when tests/ is in the graph.
find_package(Threads REQUIRED)

# Opt-in E2E reliability harness. Intentionally not registered with add_test,
# so default CTest runs do not execute it.
add_executable(thoth-reliability-harness reliability_harness.cpp)
target_compile_definitions(thoth-reliability-harness PRIVATE
    THOTH_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(thoth-reliability-harness PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-reliability-harness PRIVATE basic_agent Threads::Threads)

# Opt-in graph-recovery process campaign. Not registered with CTest.
add_executable(thoth-graph-recovery-e2e graph_recovery_e2e.cpp)
target_compile_definitions(thoth-graph-recovery-e2e PRIVATE
    THOTH_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(thoth-graph-recovery-e2e PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-graph-recovery-e2e PRIVATE basic_agent sqlite3 Threads::Threads)

# Phase 10C-1 C6 metrics recovery. Isolated stores only.
add_executable(thoth-c6-metrics-recovery-tests c6_metrics_recovery_tests.cpp)
target_include_directories(thoth-c6-metrics-recovery-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-c6-metrics-recovery-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-c6-metrics-recovery-tests COMMAND thoth-c6-metrics-recovery-tests)
set_tests_properties(thoth-c6-metrics-recovery-tests PROPERTIES
    LABELS "cognitive"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Phase 10C-2 episode checkpoint recovery. Isolated stores only.
add_executable(thoth-episode-recovery-tests episode_recovery_tests.cpp)
target_include_directories(thoth-episode-recovery-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-episode-recovery-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-episode-recovery-tests COMMAND thoth-episode-recovery-tests)
set_tests_properties(thoth-episode-recovery-tests PROPERTIES
    LABELS "cognitive"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Phase 10C-3 reflection recovery. Isolated stores only.
add_executable(thoth-reflection-recovery-tests reflection_recovery_tests.cpp)
target_include_directories(thoth-reflection-recovery-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-reflection-recovery-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-reflection-recovery-tests COMMAND thoth-reflection-recovery-tests)
set_tests_properties(thoth-reflection-recovery-tests PROPERTIES
    LABELS "cognitive"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# TC-04 routing repair: goal-activity predicates. Own temp workspace and stores.
add_executable(thoth-goal-activity-predicate-tests goal_activity_predicate_tests.cpp)
target_include_directories(thoth-goal-activity-predicate-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-goal-activity-predicate-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-goal-activity-predicate-tests COMMAND thoth-goal-activity-predicate-tests)
set_tests_properties(thoth-goal-activity-predicate-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Phase 10F-2 durable cognitive metrics outbox. Isolated stores only.
add_executable(thoth-cognitive-metrics-outbox-tests cognitive_metrics_outbox_tests.cpp)
target_include_directories(thoth-cognitive-metrics-outbox-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cognitive-metrics-outbox-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-cognitive-metrics-outbox-tests COMMAND thoth-cognitive-metrics-outbox-tests)
set_tests_properties(thoth-cognitive-metrics-outbox-tests PROPERTIES
    LABELS "cognitive"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Opt-in EGAR experience-path fixture. Not an experiment arm and not registered with CTest.
add_executable(thoth-egar-experience-e2e egar_experience_e2e.cpp)
target_include_directories(thoth-egar-experience-e2e PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-experience-e2e PRIVATE basic_agent sqlite3 Threads::Threads)

# Opt-in live EGAR lifecycle fixture. Not an experiment arm and not registered with CTest.
add_executable(thoth-egar-live-lifecycle egar_live_lifecycle.cpp)
target_include_directories(thoth-egar-live-lifecycle PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-live-lifecycle PRIVATE basic_agent sqlite3 Threads::Threads)

add_executable(thoth-synthesis-prompt-tests synthesis_prompt_tests.cpp)
target_include_directories(thoth-synthesis-prompt-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-synthesis-prompt-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-synthesis-prompt-tests COMMAND thoth-synthesis-prompt-tests)
set_tests_properties(thoth-synthesis-prompt-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-synthesis-computation-tests synthesis_computation_tests.cpp)
target_include_directories(thoth-synthesis-computation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-synthesis-computation-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-synthesis-computation-tests COMMAND thoth-synthesis-computation-tests)
set_tests_properties(thoth-synthesis-computation-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-evaluate-planner-tests evaluate_planner_tests.cpp)
target_include_directories(thoth-evaluate-planner-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-evaluate-planner-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-evaluate-planner-tests COMMAND thoth-evaluate-planner-tests)
set_tests_properties(thoth-evaluate-planner-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-evaluate-operand-binding-tests evaluate_operand_binding_tests.cpp)
target_include_directories(thoth-evaluate-operand-binding-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-evaluate-operand-binding-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-evaluate-operand-binding-tests COMMAND thoth-evaluate-operand-binding-tests)
set_tests_properties(thoth-evaluate-operand-binding-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-evaluate-intent-scaffold-tests evaluate_intent_scaffold_tests.cpp)
target_include_directories(thoth-evaluate-intent-scaffold-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-evaluate-intent-scaffold-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-evaluate-intent-scaffold-tests COMMAND thoth-evaluate-intent-scaffold-tests)
set_tests_properties(thoth-evaluate-intent-scaffold-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-trajectory-injection-format-tests trajectory_injection_format_tests.cpp)
target_include_directories(thoth-trajectory-injection-format-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-trajectory-injection-format-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-trajectory-injection-format-tests COMMAND thoth-trajectory-injection-format-tests)
set_tests_properties(thoth-trajectory-injection-format-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)


add_executable(thoth-c-direction-pilot-tests c_direction_pilot_tests.cpp)
target_include_directories(thoth-c-direction-pilot-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-c-direction-pilot-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-c-direction-pilot-tests COMMAND thoth-c-direction-pilot-tests)
set_tests_properties(thoth-c-direction-pilot-tests PROPERTIES
    LABELS "pr;unit;c-direction"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-egar-stage1-capture-tests egar_stage1_capture_tests.cpp)
target_include_directories(thoth-egar-stage1-capture-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage1-capture-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage1-capture-tests COMMAND thoth-egar-stage1-capture-tests)
set_tests_properties(thoth-egar-stage1-capture-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)


add_executable(thoth-egar-stage2-evaluation-tests egar_stage2_evaluation_tests.cpp)
target_include_directories(thoth-egar-stage2-evaluation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage2-evaluation-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage2-evaluation-tests COMMAND thoth-egar-stage2-evaluation-tests)
set_tests_properties(thoth-egar-stage2-evaluation-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-egar-stage2-slice-b-tests egar_stage2_slice_b_tests.cpp)
target_include_directories(thoth-egar-stage2-slice-b-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage2-slice-b-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage2-slice-b-tests COMMAND thoth-egar-stage2-slice-b-tests)
set_tests_properties(thoth-egar-stage2-slice-b-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-egar-stage2-slice-c-tests egar_stage2_slice_c_tests.cpp)
target_include_directories(thoth-egar-stage2-slice-c-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage2-slice-c-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage2-slice-c-tests COMMAND thoth-egar-stage2-slice-c-tests)
set_tests_properties(thoth-egar-stage2-slice-c-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-predecessor-lineage-tests predecessor_lineage_tests.cpp)
target_include_directories(thoth-predecessor-lineage-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-predecessor-lineage-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-predecessor-lineage-tests COMMAND thoth-predecessor-lineage-tests)
set_tests_properties(thoth-predecessor-lineage-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-information-requirement-tests information_requirement_tests.cpp)
target_include_directories(thoth-information-requirement-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-information-requirement-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-information-requirement-tests COMMAND thoth-information-requirement-tests)
set_tests_properties(thoth-information-requirement-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# IEGR research acquisition harness (dependency-ordered mid-LLM before retrieval + coverage gate).
# Tests/research only — not linked into production ExecutiveController.
add_executable(thoth-iegr-acquisition-harness-tests iegr_acquisition_harness_tests.cpp)
target_include_directories(thoth-iegr-acquisition-harness-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
    ${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(thoth-iegr-acquisition-harness-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-iegr-acquisition-harness-tests COMMAND thoth-iegr-acquisition-harness-tests)
set_tests_properties(thoth-iegr-acquisition-harness-tests PROPERTIES
    LABELS "pr;unit;iegr-research"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# IEGR research index helper — production-equivalent TF-IDF init + dense-only ablation.
add_executable(thoth-iegr-research-index-tests iegr_research_index_tests.cpp)
target_include_directories(thoth-iegr-research-index-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
    ${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(thoth-iegr-research-index-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-iegr-research-index-tests COMMAND thoth-iegr-research-index-tests)
set_tests_properties(thoth-iegr-research-index-tests PROPERTIES
    LABELS "pr;unit;iegr-research"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-iegr-research-index-tests)

add_executable(thoth-mid-episode-assessment-tests mid_episode_assessment_tests.cpp)
target_include_directories(thoth-mid-episode-assessment-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-mid-episode-assessment-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-mid-episode-assessment-tests COMMAND thoth-mid-episode-assessment-tests)
set_tests_properties(thoth-mid-episode-assessment-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-evaluate-tool-tests evaluate_tool_tests.cpp)
target_include_directories(thoth-evaluate-tool-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-evaluate-tool-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-evaluate-tool-tests COMMAND thoth-evaluate-tool-tests)
set_tests_properties(thoth-evaluate-tool-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-evaluate-auth-tests evaluate_auth_tests.cpp)
target_include_directories(thoth-evaluate-auth-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-evaluate-auth-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-evaluate-auth-tests COMMAND thoth-evaluate-auth-tests)
set_tests_properties(thoth-evaluate-auth-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-tool-auth-tests tool_auth_tests.cpp)
target_include_directories(thoth-tool-auth-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-tool-auth-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-tool-auth-tests COMMAND thoth-tool-auth-tests)
set_tests_properties(thoth-tool-auth-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-tool-auth-tests)

add_executable(thoth-web-scrape-policy-tests web_scrape_policy_tests.cpp)
target_include_directories(thoth-web-scrape-policy-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-web-scrape-policy-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-web-scrape-policy-tests COMMAND thoth-web-scrape-policy-tests)
set_tests_properties(thoth-web-scrape-policy-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-web-scrape-policy-tests)

add_executable(thoth-m05-policy-tests m05_policy_tests.cpp)
target_include_directories(thoth-m05-policy-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-m05-policy-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-m05-policy-tests COMMAND thoth-m05-policy-tests)
set_tests_properties(thoth-m05-policy-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-m05-policy-tests)

add_executable(thoth-experimental-prompt-capture-tests experimental_prompt_capture_tests.cpp)
target_include_directories(thoth-experimental-prompt-capture-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-experimental-prompt-capture-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-experimental-prompt-capture-tests COMMAND thoth-experimental-prompt-capture-tests)
set_tests_properties(thoth-experimental-prompt-capture-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-egar-stage3-skeleton-tests egar_stage3_skeleton_tests.cpp)
target_include_directories(thoth-egar-stage3-skeleton-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage3-skeleton-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage3-skeleton-tests COMMAND thoth-egar-stage3-skeleton-tests)
set_tests_properties(thoth-egar-stage3-skeleton-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-egar-stage32-methodology-tests egar_stage32_methodology_tests.cpp)
target_include_directories(thoth-egar-stage32-methodology-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-stage32-methodology-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-egar-stage32-methodology-tests COMMAND thoth-egar-stage32-methodology-tests)
set_tests_properties(thoth-egar-stage32-methodology-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-chat-context-budget-tests chat_context_budget_tests.cpp)
target_include_directories(thoth-chat-context-budget-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-chat-context-budget-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-chat-context-budget-tests COMMAND thoth-chat-context-budget-tests)
set_tests_properties(thoth-chat-context-budget-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)


add_executable(thoth-embed-safety-tests embed_safety_tests.cpp)
target_include_directories(thoth-embed-safety-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-embed-safety-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-embed-safety-tests COMMAND thoth-embed-safety-tests)
set_tests_properties(thoth-embed-safety-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-dense-query-embed-reuse-tests dense_query_embed_reuse_tests.cpp)
target_include_directories(thoth-dense-query-embed-reuse-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-dense-query-embed-reuse-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-dense-query-embed-reuse-tests COMMAND thoth-dense-query-embed-reuse-tests)
set_tests_properties(thoth-dense-query-embed-reuse-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-dense-query-embed-reuse-tests)

add_executable(thoth-planner-goal-embed-reuse-tests planner_goal_embed_reuse_tests.cpp)
target_include_directories(thoth-planner-goal-embed-reuse-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-planner-goal-embed-reuse-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-planner-goal-embed-reuse-tests COMMAND thoth-planner-goal-embed-reuse-tests)
set_tests_properties(thoth-planner-goal-embed-reuse-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-planner-goal-embed-reuse-tests)

add_executable(thoth-cognitive-state-embed-reuse-tests cognitive_state_embed_reuse_tests.cpp)
target_include_directories(thoth-cognitive-state-embed-reuse-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cognitive-state-embed-reuse-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-cognitive-state-embed-reuse-tests COMMAND thoth-cognitive-state-embed-reuse-tests)
set_tests_properties(thoth-cognitive-state-embed-reuse-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-cognitive-state-embed-reuse-tests)

add_executable(thoth-trajectory-goal-isolation-tests trajectory_goal_isolation_tests.cpp)
target_include_directories(thoth-trajectory-goal-isolation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-trajectory-goal-isolation-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-trajectory-goal-isolation-tests COMMAND thoth-trajectory-goal-isolation-tests)
set_tests_properties(thoth-trajectory-goal-isolation-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-trajectory-goal-isolation-tests)

add_executable(thoth-cross-plan-result-isolation-tests cross_plan_result_isolation_tests.cpp)
target_include_directories(thoth-cross-plan-result-isolation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cross-plan-result-isolation-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-cross-plan-result-isolation-tests COMMAND thoth-cross-plan-result-isolation-tests)
set_tests_properties(thoth-cross-plan-result-isolation-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-cross-plan-result-isolation-tests)

# Opt-in Stage 2A offline applicability evaluation (not registered with CTest).
add_executable(thoth-egar-applicability-2a-eval egar_applicability_2a_eval.cpp)
target_include_directories(thoth-egar-applicability-2a-eval PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-applicability-2a-eval PRIVATE basic_agent sqlite3 Threads::Threads)


# EV-1 experience-value pilot harness (self-test on CTest; --pilot is opt-in).
add_executable(thoth-egar-ev1-pilot egar_ev1_pilot.cpp
    ${CMAKE_SOURCE_DIR}/external/basic_agent/src/alp_sha256.cpp)
target_include_directories(thoth-egar-ev1-pilot PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-egar-ev1-pilot PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-egar-ev1-pilot-self-test COMMAND thoth-egar-ev1-pilot --self-test)
set_tests_properties(thoth-egar-ev1-pilot-self-test PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-graph-reinforcement-log-tests graph_reinforcement_log_tests.cpp)
target_include_directories(thoth-graph-reinforcement-log-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-graph-reinforcement-log-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-graph-reinforcement-log-tests COMMAND thoth-graph-reinforcement-log-tests)
set_tests_properties(thoth-graph-reinforcement-log-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-core-tests unit_tests.cpp)
target_compile_definitions(thoth-core-tests PRIVATE
    THOTH_HAS_GUI=0
    THOTH_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_include_directories(thoth-core-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/includes
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-core-tests PRIVATE basic_agent alp_migration sqlite3 CURL::libcurl Threads::Threads)
add_test(NAME thoth-core-tests COMMAND thoth-core-tests)
set_tests_properties(thoth-core-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 1800
)

add_executable(thoth-synthesis-output-guard-tests synthesis_output_guard_tests.cpp)
target_include_directories(thoth-synthesis-output-guard-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
)
target_link_libraries(thoth-synthesis-output-guard-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-synthesis-output-guard-tests COMMAND thoth-synthesis-output-guard-tests)
set_tests_properties(thoth-synthesis-output-guard-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)


add_executable(thoth-generate-call-chat-routing-tests generate_call_chat_routing_tests.cpp)
target_include_directories(thoth-generate-call-chat-routing-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
)
target_link_libraries(thoth-generate-call-chat-routing-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-generate-call-chat-routing-tests COMMAND thoth-generate-call-chat-routing-tests)
set_tests_properties(thoth-generate-call-chat-routing-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-cm1-tests cm1_telemetry_tests.cpp)
target_include_directories(thoth-cm1-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cm1-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-cm1-tests COMMAND thoth-cm1-tests)
set_tests_properties(thoth-cm1-tests PROPERTIES
    LABELS "pr;unit;cm1"
    TIMEOUT 180
)
thoth_isolate_test(thoth-cm1-tests)

add_executable(thoth-cm1-twin-equivalence cm1_twin_equivalence.cpp)
target_include_directories(thoth-cm1-twin-equivalence PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cm1-twin-equivalence PRIVATE basic_agent sqlite3 Threads::Threads)
# Opt-in verification harness. Not an official EGAR experiment gate.
add_test(NAME thoth-cm1-twin-equivalence COMMAND thoth-cm1-twin-equivalence)
set_tests_properties(thoth-cm1-twin-equivalence PROPERTIES
    LABELS "cm1;verification"
    TIMEOUT 180
)

# Live evidence-judgment benchmark. Not registered with CTest: it calls the
# local model and is not an EGAR, graph, or longitudinal gate.
add_executable(thoth-cm1-live-evidence cm1_live_evidence.cpp)
target_include_directories(thoth-cm1-live-evidence PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cm1-live-evidence PRIVATE basic_agent sqlite3 Threads::Threads)

# Live controller E2E for the single-passage baseline and the two-passage
# scenario. Not registered with CTest. It calls the local model. Run only
# with an explicit operator request.
add_executable(thoth-cm1-live-controller cm1_live_controller.cpp)
target_include_directories(thoth-cm1-live-controller PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cm1-live-controller PRIVATE basic_agent sqlite3 Threads::Threads)

# Live claim-discovery retrieval check. Not registered with CTest: it calls the
# local embedding server and is not part of the offline CM-1 regression set.
add_executable(thoth-cm1-live-discovery cm1_live_discovery.cpp)
target_include_directories(thoth-cm1-live-discovery PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-cm1-live-discovery PRIVATE basic_agent sqlite3 Threads::Threads)

# EGAR-LX Package 1. Each case is a new process so the containment flag starts off.
add_executable(thoth-containment-tests containment_tests.cpp)
target_include_directories(thoth-containment-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-containment-tests PRIVATE basic_agent Threads::Threads)
set(THOTH_CONTAINMENT_CASES
    chat_web_scrape
    chat_code_modify
    workflow_tool_retry
    retrieval_payload_tool
    retrieval_payload_tool_name
    retrieval_step_tool
    retrieval_empty_and_nonstr
    ordinary_retrieval
    resumed_tool_step
    confirm_status
    no_confirmation
    confirmed_true
    disabled_behavior
    production_goal_path
    fixed_evidence_goal
    step_failed_metadata
)
foreach(case IN LISTS THOTH_CONTAINMENT_CASES)
    add_test(NAME containment-${case} COMMAND thoth-containment-tests ${case})
    set_tests_properties(containment-${case} PROPERTIES
        LABELS "pr;unit;containment"
        TIMEOUT 120
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
endforeach()

add_executable(thoth-fixed-evidence-goal-tests fixed_evidence_goal_run_tests.cpp)
target_include_directories(thoth-fixed-evidence-goal-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-fixed-evidence-goal-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME fixed-evidence-goal-contained
    COMMAND thoth-fixed-evidence-goal-tests contained)
add_test(NAME fixed-evidence-goal-one-process
    COMMAND thoth-fixed-evidence-goal-tests one_goal)
add_test(NAME fixed-evidence-goal-invalid
    COMMAND thoth-fixed-evidence-goal-tests invalid $<TARGET_FILE:thoth-engine>)
set_tests_properties(
    fixed-evidence-goal-contained
    fixed-evidence-goal-one-process
    fixed-evidence-goal-invalid
    PROPERTIES
        LABELS "pr;unit;containment"
        TIMEOUT 60
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-goal-wall-clock-budget-tests goal_wall_clock_budget_tests.cpp)
target_include_directories(thoth-goal-wall-clock-budget-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-goal-wall-clock-budget-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-goal-wall-clock-budget-tests COMMAND thoth-goal-wall-clock-budget-tests)
set_tests_properties(thoth-goal-wall-clock-budget-tests PROPERTIES
    LABELS "pr;unit;cognitive"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-fixed-plan-run-tests fixed_plan_run_tests.cpp)
target_include_directories(thoth-fixed-plan-run-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-fixed-plan-run-tests PRIVATE basic_agent Threads::Threads)
foreach(case IN ITEMS valid invalid absent helpers spine)
    add_test(NAME fixed-plan-${case}
        COMMAND thoth-fixed-plan-run-tests ${case})
endforeach()
add_test(NAME fixed-plan-cli
    COMMAND thoth-fixed-plan-run-tests cli $<TARGET_FILE:thoth-engine>)
set_tests_properties(
    fixed-plan-valid
    fixed-plan-invalid
    fixed-plan-absent
    fixed-plan-helpers
    fixed-plan-spine
    fixed-plan-cli
    PROPERTIES
        LABELS "pr;unit;fixed-plan"
        TIMEOUT 60
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-embedding-failure-deadlock-tests embedding_failure_deadlock_tests.cpp)
target_include_directories(thoth-embedding-failure-deadlock-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-embedding-failure-deadlock-tests PRIVATE basic_agent Threads::Threads)
foreach(case IN ITEMS live_fail healthy resume_fail current_fail goal_fail step_fail fixed_fail)
    add_test(NAME embed-deadlock-${case}
        COMMAND thoth-embedding-failure-deadlock-tests ${case})
endforeach()
set_tests_properties(
    embed-deadlock-live_fail
    embed-deadlock-healthy
    embed-deadlock-resume_fail
    embed-deadlock-current_fail
    embed-deadlock-goal_fail
    embed-deadlock-step_fail
    embed-deadlock-fixed_fail
    PROPERTIES
        LABELS "pr;unit;embed-deadlock"
        TIMEOUT 30
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-workspace-index-tests workspace_index_run_tests.cpp)
target_include_directories(thoth-workspace-index-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-workspace-index-tests PRIVATE basic_agent Threads::Threads)
foreach(case IN ITEMS persist no_evidence preserve isolate)
    add_test(NAME workspace-index-${case}
        COMMAND thoth-workspace-index-tests ${case})
endforeach()
add_test(NAME workspace-index-cli
    COMMAND thoth-workspace-index-tests cli $<TARGET_FILE:thoth-engine>)
set_tests_properties(
    workspace-index-persist
    workspace-index-no_evidence
    workspace-index-preserve
    workspace-index-isolate
    workspace-index-cli
    PROPERTIES
        LABELS "pr;unit"
        TIMEOUT 60
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-fixed-evidence-retrieval-scope-tests
    fixed_evidence_retrieval_scope_tests.cpp)
target_include_directories(thoth-fixed-evidence-retrieval-scope-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-fixed-evidence-retrieval-scope-tests PRIVATE basic_agent Threads::Threads)
foreach(case IN ITEMS authorized sibling symlink duplicate empty production containment reject retrieval copied_index)
    add_test(NAME fixed-evidence-scope-${case}
        COMMAND thoth-fixed-evidence-retrieval-scope-tests ${case})
endforeach()
set_tests_properties(
    fixed-evidence-scope-authorized
    fixed-evidence-scope-sibling
    fixed-evidence-scope-symlink
    fixed-evidence-scope-duplicate
    fixed-evidence-scope-empty
    fixed-evidence-scope-production
    fixed-evidence-scope-containment
    fixed-evidence-scope-reject
    fixed-evidence-scope-retrieval
    fixed-evidence-scope-copied_index
    PROPERTIES
        LABELS "pr;unit"
        TIMEOUT 60
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

find_package(SQLite3 REQUIRED)
add_executable(thoth-memory-snapshot-tests memory_snapshot_tests.cpp)
target_include_directories(thoth-memory-snapshot-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-memory-snapshot-tests PRIVATE basic_agent SQLite::SQLite3 Threads::Threads)
foreach(case IN ITEMS missing incomplete invalid_wal count_mismatch wal_snapshot)
    add_test(NAME memory-snapshot-${case}
        COMMAND thoth-memory-snapshot-tests ${case})
endforeach()
foreach(case IN ITEMS snapshot goal)
    add_test(NAME memory-snapshot-${case}
        COMMAND thoth-memory-snapshot-tests ${case} $<TARGET_FILE:thoth-engine>)
endforeach()
set_tests_properties(
    memory-snapshot-missing
    memory-snapshot-incomplete
    memory-snapshot-invalid_wal
    memory-snapshot-count_mismatch
    memory-snapshot-wal_snapshot
    memory-snapshot-snapshot
    memory-snapshot-goal
    PROPERTIES
        LABELS "pr;unit"
        TIMEOUT 60
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Runs alone in its own process: the SQLite memory checks read a process-wide counter.
add_executable(thoth-sqlite-repository-lifecycle-tests sqlite_repository_lifecycle_tests.cpp)
target_include_directories(thoth-sqlite-repository-lifecycle-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-sqlite-repository-lifecycle-tests PRIVATE basic_agent SQLite::SQLite3 Threads::Threads)
add_test(NAME thoth-sqlite-repository-lifecycle-tests COMMAND thoth-sqlite-repository-lifecycle-tests)
set_tests_properties(thoth-sqlite-repository-lifecycle-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_executable(thoth-synthetic-ab-pilot-tests synthetic_ab_pilot_tests.cpp)
target_include_directories(thoth-synthetic-ab-pilot-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-synthetic-ab-pilot-tests PRIVATE basic_agent Threads::Threads)
target_compile_definitions(thoth-synthetic-ab-pilot-tests PRIVATE
    THOTH_EGAR_R3_LOADER_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/egar_r3_loader"
)
foreach(case IN ITEMS identity_match identity_digest identity_model identity_retrieval identity_evidence identity_goal exit_required library_missing live_identity arm_order_schedule egar_r3_loader_hashes egar_r3_loader_assignments egar_r3_loader_missing_manifest egar_r3_loader_invalid_seed)
    add_test(NAME synthetic-ab-${case}
        COMMAND thoth-synthetic-ab-pilot-tests ${case})
endforeach()
add_test(NAME synthetic-ab-library-resolve
    COMMAND thoth-synthetic-ab-pilot-tests library_resolve $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-pilot
    COMMAND thoth-synthetic-ab-pilot-tests pilot $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-arm-order-b-first
    COMMAND thoth-synthetic-ab-pilot-tests arm_order_b_first $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-arm-order-incomplete
    COMMAND thoth-synthetic-ab-pilot-tests arm_order_incomplete $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-acquisition-only
    COMMAND thoth-synthetic-ab-pilot-tests acquisition_only $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-evaluation-from-frozen
    COMMAND thoth-synthetic-ab-pilot-tests evaluation_from_frozen $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-frozen-tamper
    COMMAND thoth-synthetic-ab-pilot-tests frozen_tamper $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-identity-mismatch-from-frozen
    COMMAND thoth-synthetic-ab-pilot-tests identity_mismatch_from_frozen $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-empty-template-tamper
    COMMAND thoth-synthetic-ab-pilot-tests empty_template_tamper $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-frozen-count-mismatch
    COMMAND thoth-synthetic-ab-pilot-tests frozen_count_mismatch $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-image-digest-require-unavailable
    COMMAND thoth-synthetic-ab-pilot-tests image_digest_require_unavailable $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-frozen-count-inspection-readonly
    COMMAND thoth-synthetic-ab-pilot-tests frozen_count_inspection_readonly $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-live-pair
    COMMAND thoth-synthetic-ab-pilot-tests live_pair $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-live-phase-split
    COMMAND thoth-synthetic-ab-pilot-tests live_phase_split $<TARGET_FILE:thoth-engine>)
add_test(NAME synthetic-ab-egar-r3-acquisition
    COMMAND thoth-synthetic-ab-pilot-tests egar_r3_acquisition $<TARGET_FILE:thoth-engine>)
set_tests_properties(
    synthetic-ab-identity_match
    synthetic-ab-identity_digest
    synthetic-ab-identity_model
    synthetic-ab-identity_retrieval
    synthetic-ab-identity_evidence
    synthetic-ab-identity_goal
    synthetic-ab-exit_required
    synthetic-ab-library_missing
    synthetic-ab-live_identity
    synthetic-ab-arm_order_schedule
    synthetic-ab-egar_r3_loader_hashes
    synthetic-ab-egar_r3_loader_assignments
    synthetic-ab-egar_r3_loader_missing_manifest
    synthetic-ab-egar_r3_loader_invalid_seed
    synthetic-ab-library-resolve
    PROPERTIES
        LABELS "pr;unit"
        TIMEOUT 30
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(synthetic-ab-pilot PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 180
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(
    synthetic-ab-arm-order-b-first
    synthetic-ab-arm-order-incomplete
    synthetic-ab-acquisition-only
    synthetic-ab-evaluation-from-frozen
    synthetic-ab-frozen-tamper
    synthetic-ab-identity-mismatch-from-frozen
    synthetic-ab-empty-template-tamper
    synthetic-ab-frozen-count-mismatch
    synthetic-ab-image-digest-require-unavailable
    synthetic-ab-frozen-count-inspection-readonly
    PROPERTIES
        LABELS "pr;unit"
        TIMEOUT 180
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(synthetic-ab-live-pair PROPERTIES
    LABELS "live"
    TIMEOUT 2400
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
set_tests_properties(synthetic-ab-live-phase-split PROPERTIES
    LABELS "live"
    TIMEOUT 3600
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
# Operator Live acquisition for EGAR-LX R3. Evaluation is intentionally not a CTest
# target: it requires an explicit acquisition manifest path and arm_order_seed.
set_tests_properties(synthetic-ab-egar-r3-acquisition PROPERTIES
    LABELS "live"
    TIMEOUT 28800
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# Research-integrity check of the private EGAR-LX R3 pilot (frozen 4+4 assignment and
# hashes). Opt-in only; requires EGAR_PILOT_ROOT and fails when it is unset.
option(THOTH_EGAR_R3_PILOT_INTEGRITY
    "Register the private EGAR-LX R3 pilot integrity test (requires EGAR_PILOT_ROOT)" OFF)
if(THOTH_EGAR_R3_PILOT_INTEGRITY)
    add_test(NAME synthetic-ab-egar_r3_pilot_integrity
        COMMAND thoth-synthetic-ab-pilot-tests egar_r3_pilot_integrity)
    set_tests_properties(synthetic-ab-egar_r3_pilot_integrity PROPERTIES
        LABELS "research"
        TIMEOUT 30
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
endif()

if(THOTH_BUILD_GUI)
    add_executable(thoth-gui-tests
        unit_tests.cpp
        ${CMAKE_SOURCE_DIR}/src/AgentInterface.cpp
        ${CMAKE_SOURCE_DIR}/src/local_agent_backend.cpp
        ${CMAKE_SOURCE_DIR}/src/remote_agent_backend.cpp
    )
    target_compile_definitions(thoth-gui-tests PRIVATE
        THOTH_HAS_GUI=1
        THOTH_GUI_TESTS_ONLY=1
        THOTH_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_include_directories(thoth-gui-tests PRIVATE
        ${CMAKE_SOURCE_DIR}/includes
        ${CMAKE_SOURCE_DIR}/external/basic_agent/include
        ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
        ${wxWidgets_INCLUDE_DIRS}
    )
    target_link_libraries(thoth-gui-tests PRIVATE
        basic_agent
        alp_migration
        sqlite3
        ${wxWidgets_LIBRARIES}
        ${CURL_LIBRARIES}
    )
    add_test(NAME thoth-gui-tests COMMAND thoth-gui-tests)
    set_tests_properties(thoth-gui-tests PROPERTIES
        LABELS "gui"
        TIMEOUT 300
    )
endif()

# Build-level compatibility alias — not a CTest entry. Run tests via
# ctest -R thoth-core-tests (and ctest -L gui for GUI tests).
add_custom_target(thoth-unit-tests
    DEPENDS thoth-core-tests
    COMMENT "Build alias — run ctest -R thoth-core-tests; GUI: ctest -L gui"
)
if(THOTH_BUILD_GUI)
    add_dependencies(thoth-unit-tests thoth-gui-tests)
endif()

if(TARGET run_reflection_ab_benchmark)
    add_test(NAME reflection-ab-benchmark COMMAND run_reflection_ab_benchmark)
    set_tests_properties(reflection-ab-benchmark PROPERTIES
        LABELS "pr;fast;cognitive"
        TIMEOUT 120
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    thoth_isolate_test(reflection-ab-benchmark)
endif()

if(TARGET run_robustness_suite)
    add_test(NAME robustness-suite COMMAND run_robustness_suite)
    set_tests_properties(robustness-suite PROPERTIES
        LABELS "pr;fast;cognitive"
        TIMEOUT 180
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    thoth_isolate_test(robustness-suite)
endif()

if(TARGET run_trajectory_ablation_benchmark)
    add_test(NAME trajectory-ablation-benchmark COMMAND run_trajectory_ablation_benchmark --sample 2)
    set_tests_properties(trajectory-ablation-benchmark PROPERTIES
        LABELS "pr;fast;cognitive"
        TIMEOUT 300
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        ENVIRONMENT "THOTH_TRAJECTORY_ABLATION_TFIDF=1"
    )
    # Synthetic stand-ins named like the research papers; the TF-IDF smoke checks
    # wiring and E1 identity only. Authoritative runs use the real corpus.
    thoth_isolate_test(trajectory-ablation-benchmark ISOLATED_PROJECT_ROOT
        SEED_DOCS ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/trajectory_ablation_corpus)
endif()

if(TARGET run_episodic_learning_benchmark)
    add_test(NAME episodic-learning-benchmark COMMAND run_episodic_learning_benchmark)
    set_tests_properties(episodic-learning-benchmark PROPERTIES
        LABELS "pr;fast;cognitive"
        TIMEOUT 180
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
    thoth_isolate_test(episodic-learning-benchmark)
endif()

add_test(NAME c64-longitudinal-analyzer COMMAND python3 scripts/test_c64_longitudinal_analyzer.py)
set_tests_properties(c64-longitudinal-analyzer PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_test(NAME c64-window-attribution COMMAND python3 scripts/test_c64_window.py)
set_tests_properties(c64-window-attribution PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_test(NAME c64-environment-identity COMMAND python3 scripts/test_c64_environment_identity.py)
set_tests_properties(c64-environment-identity PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_test(NAME c6-longitudinal-join COMMAND python3 scripts/test_c6_longitudinal_join.py)
set_tests_properties(c6-longitudinal-join PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_test(NAME c6-longitudinal-analyzer COMMAND python3 scripts/test_c6_longitudinal_analyzer.py)
set_tests_properties(c6-longitudinal-analyzer PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

add_test(NAME c6-longitudinal-reporting COMMAND python3 scripts/test_c6_longitudinal_reporting.py)
set_tests_properties(c6-longitudinal-reporting PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 120
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# M0.2: resolved Compose Engine publishes must stay on IPv4 loopback.
add_test(NAME thoth-compose-loopback-publish COMMAND python3 scripts/test_compose_loopback_publish.py)
set_tests_properties(thoth-compose-loopback-publish PROPERTIES
    LABELS "pr;fast"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

option(THOTH_TEST_SUITE_FULL "Register nightly Ollama TEST_SUITE (--full) in CTest" OFF)
if(THOTH_TEST_SUITE_FULL)
    add_test(NAME test-suite-full COMMAND run_test_suite --full)
    set_tests_properties(test-suite-full PROPERTIES
        LABELS "nightly;ollama;cognitive"
        TIMEOUT 3600
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    )
endif()

# GRAG-CORE-VALIDATION-v1 — research-only math + synthetic-vector verification.
# Links grag_core_validation static lib (not production libbasic_agent contents).
# No embedding / LLM / real corpus (docs/GRAG_CORE_VALIDATION_PROTOCOL.md).
add_executable(thoth-grag-core-validation-tests grag_core_validation_tests.cpp)
target_include_directories(thoth-grag-core-validation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-grag-core-validation-tests PRIVATE
    grag_core_validation
    basic_agent
    Threads::Threads
)
add_test(NAME thoth-grag-core-validation-tests COMMAND thoth-grag-core-validation-tests)
set_tests_properties(thoth-grag-core-validation-tests PROPERTIES
    LABELS "pr;unit;grag-core-validation"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# E3.1 deterministic LCS scorer. Offline fixtures only; isolated so PlanParser
# traces cannot write the checkout agent_workspace/.
add_executable(thoth-e3-scr-scorer-tests e3_scr_scorer_tests.cpp)
target_include_directories(thoth-e3-scr-scorer-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-e3-scr-scorer-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-e3-scr-scorer-tests COMMAND thoth-e3-scr-scorer-tests)
set_tests_properties(thoth-e3-scr-scorer-tests PROPERTIES
    LABELS "pr;unit;e3"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-e3-scr-scorer-tests)

# E3.2 isolated acquisition and strategy-record transfer. Fixture trajectories
# only; no live generation. Isolated so promotion cannot touch host memory.
add_executable(thoth-e3-strategy-transfer-tests e3_strategy_transfer_tests.cpp)
target_include_directories(thoth-e3-strategy-transfer-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-e3-strategy-transfer-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-e3-strategy-transfer-tests COMMAND thoth-e3-strategy-transfer-tests)
set_tests_properties(thoth-e3-strategy-transfer-tests PROPERTIES
    LABELS "pr;unit;e3"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-e3-strategy-transfer-tests)

# E3.3 isolated OFF/SHAM/ON runner. Fake inference and fixture strategies only.
add_executable(thoth-e3-arm-runner-tests e3_arm_runner_tests.cpp)
target_include_directories(thoth-e3-arm-runner-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-e3-arm-runner-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-e3-arm-runner-tests COMMAND thoth-e3-arm-runner-tests)
set_tests_properties(thoth-e3-arm-runner-tests PROPERTIES
    LABELS "pr;unit;e3"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-e3-arm-runner-tests)

# E3.4 JSONL reporting and integrated CI harness. Fake inference only;
# official_scoring remains false. Isolated logs keep e3_scr.jsonl off the host.
add_executable(thoth-e3-harness-tests e3_harness_tests.cpp)
target_include_directories(thoth-e3-harness-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-e3-harness-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-e3-harness-tests COMMAND thoth-e3-harness-tests)
set_tests_properties(thoth-e3-harness-tests PROPERTIES
    LABELS "pr;unit;e3"
    TIMEOUT 180
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-e3-harness-tests)

# Bounded in-plan information-gap recovery. Default OFF. Mock inference only.
add_executable(thoth-in-plan-information-gap-recovery-tests
    in_plan_information_gap_recovery_tests.cpp)
target_include_directories(thoth-in-plan-information-gap-recovery-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-in-plan-information-gap-recovery-tests PRIVATE
    basic_agent Threads::Threads)
add_test(NAME thoth-in-plan-information-gap-recovery-tests
    COMMAND thoth-in-plan-information-gap-recovery-tests)
set_tests_properties(thoth-in-plan-information-gap-recovery-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 180
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-in-plan-information-gap-recovery-tests)

# F.1 read-only lifecycle observation projection. No runtime cognition dependency.
add_executable(thoth-lifecycle-observation-tests lifecycle_observation_tests.cpp)
target_include_directories(thoth-lifecycle-observation-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-lifecycle-observation-tests PRIVATE basic_agent Threads::Threads)
add_test(NAME thoth-lifecycle-observation-tests COMMAND thoth-lifecycle-observation-tests)
set_tests_properties(thoth-lifecycle-observation-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 60
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)

# F.4.3 read-only lifecycle assembly and --inspect-lifecycle.
add_executable(thoth-lifecycle-assembly-tests lifecycle_assembly_tests.cpp)
target_include_directories(thoth-lifecycle-assembly-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-lifecycle-assembly-tests PRIVATE basic_agent Threads::Threads)
add_dependencies(thoth-lifecycle-assembly-tests thoth-engine)
add_test(NAME thoth-lifecycle-assembly-tests
    COMMAND thoth-lifecycle-assembly-tests $<TARGET_FILE:thoth-engine>)
set_tests_properties(thoth-lifecycle-assembly-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 90
)
thoth_isolate_test(thoth-lifecycle-assembly-tests ISOLATED_PROJECT_ROOT)

# F.3 embedding request telemetry at the EmbeddingEngine provider boundary.
add_executable(thoth-embedding-request-telemetry-tests embedding_request_telemetry_tests.cpp)
target_include_directories(thoth-embedding-request-telemetry-tests PRIVATE
    ${CMAKE_SOURCE_DIR}/external/basic_agent/include
    ${CMAKE_SOURCE_DIR}/external/basic_agent/third_party
)
target_link_libraries(thoth-embedding-request-telemetry-tests PRIVATE basic_agent sqlite3 Threads::Threads)
add_test(NAME thoth-embedding-request-telemetry-tests COMMAND thoth-embedding-request-telemetry-tests)
set_tests_properties(thoth-embedding-request-telemetry-tests PROPERTIES
    LABELS "pr;unit"
    TIMEOUT 90
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
)
thoth_isolate_test(thoth-embedding-request-telemetry-tests)
