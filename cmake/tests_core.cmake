# The tests of each layer of `src/`, one for each file.

blinky_test(app_memory_test tests/base/app_memory_test.c)
blinky_test(app_struct_test tests/base/app_struct_test.c)
blinky_test(users_test tests/base/users_test.c)
blinky_test(arena_test tests/base/arena_test.c)
blinky_test(assert_test tests/base/assert_test.c)
blinky_test(bytes_test tests/base/bytes_test.c)
blinky_test(bidi_test tests/base/bidi_test.c tests/base/bidi_model.c)
include(cmake/unicode_tests.cmake)
blinky_test(bidi_unicode_test tests/base/bidi_unicode_test.c)
target_compile_definitions(bidi_unicode_test PRIVATE
  "TEST_UNICODE_TESTS=\"${unicode_tests_folder}\"")
blinky_test_split(bidi_unicode_test 5)
blinky_test(direction_test tests/base/direction_test.c)
blinky_test(fold_test tests/base/fold_test.c)
blinky_test(letter_case_test tests/base/letter_case_test.c)
set(colours tests/rules/colours.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(grammar_data_test tests/rules/grammar_data_test.c ${colours})
blinky_test(grammar_test tests/rules/grammar_test.c ${colours})
blinky_test(grapheme_test tests/base/grapheme_test.c)
blinky_test(divide_test tests/base/divide_test.c)
blinky_test(pieces_test tests/base/pieces_test.c)
blinky_test(seen_test tests/base/seen_test.c)
blinky_test(sort_test tests/base/sort_test.c)
blinky_test(stretches_test tests/base/stretches_test.c tests/base/stretches_model.c)
blinky_test(tree_nodes_test tests/base/tree_nodes_test.c)
blinky_test(tree_test tests/base/tree_test.c tests/base/tree_model.c tests/base/tree_check.c)
blinky_test(utf8_test tests/base/utf8_test.c)
blinky_test(columns_test tests/edit/columns_test.c tests/text/spelled.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c
  tools/json/json.c)
target_include_directories(columns_test PRIVATE tools/json)
blinky_test(counted_test tests/edit/counted_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(cursor_test tests/edit/cursor_test.c)
blinky_test(cursors_test tests/edit/cursors_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(editor_test tests/edit/editor_test.c tests/text/app.c tests/text/document_check.c
  tests/text/keeper.c tests/base/tree_check.c)
blinky_test(edits_test tests/edit/edits_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(tokens_test tests/edit/tokens_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(colours_test tests/edit/colours_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(executor_test tests/edit/executor_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(spots_test tests/edit/spots_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(moves_test tests/edit/moves_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(indent_test tests/edit/indent_test.c tests/parity/grammar_record.c tools/json/json.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(indent_test PRIVATE tools/json)
set(folds tests/language/heads.c tests/text/app.c)
blinky_test(fold_commands_test tests/language/fold_commands_test.c
  tests/language/folds_world.c ${folds})
target_link_libraries(fold_commands_test PRIVATE blinky_grammars)
blinky_test(fold_given_test tests/language/fold_given_test.c)
blinky_test(fold_monaco_test tests/language/fold_monaco_test.c tests/language/folds_world.c
  ${folds})
target_link_libraries(fold_monaco_test PRIVATE blinky_grammars)
blinky_test(fold_ranges_test tests/language/fold_ranges_test.c tests/language/folds_model.c
  tests/text/line_edits.c
  tests/text/marker.c ${folds})
target_link_libraries(fold_ranges_test PRIVATE blinky_grammars)
blinky_test(fold_scan_test tests/language/fold_scan_test.c tests/language/folds_world.c ${folds})
target_link_libraries(fold_scan_test PRIVATE blinky_grammars)
blinky_test(folds_test tests/language/folds_test.c tests/language/folds_model.c
  tests/text/line_edits.c
  tests/language/folds_world.c tests/text/marker.c ${folds})
target_link_libraries(folds_test PRIVATE blinky_grammars)
blinky_test(server_tokens_test tests/language/server_tokens_test.c tests/text/app.c)
blinky_test(given_tokens_test tests/language/given_tokens_test.c tests/language/given_model.c
  tests/text/app.c)
blinky_test(guides_test tests/language/guides_test.c ${folds})
target_link_libraries(guides_test PRIVATE blinky_grammars)
blinky_test(guides_monaco_test tests/language/guides_monaco_test.c tests/language/folds_world.c
  ${folds})
target_link_libraries(guides_monaco_test PRIVATE blinky_grammars)
blinky_test(indents_test tests/language/indents_test.c tests/language/indents_model.c
  tests/text/line_edits.c
  tests/base/tree_check.c ${folds})
target_link_libraries(indents_test PRIVATE blinky_grammars)
blinky_test(typing_test tests/edit/typing_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(brackets_test tests/edit/brackets_test.c tests/edit/brackets_model.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(brackets_kept_test tests/edit/brackets_kept_test.c tests/edit/brackets_model.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
set(bracket_items tests/language/bracket_items.c tests/text/app.c)
blinky_test(bracket_tree_test tests/language/bracket_tree_test.c ${bracket_items})
target_link_libraries(bracket_tree_test PRIVATE blinky_grammars)
blinky_test(bracket_rest_test tests/language/bracket_rest_test.c ${bracket_items})
target_link_libraries(bracket_rest_test PRIVATE blinky_grammars)
blinky_test(bracket_state_test tests/language/bracket_state_test.c ${bracket_items})
target_link_libraries(bracket_state_test PRIVATE blinky_grammars)
blinky_test(bracket_walk_test tests/language/bracket_walk_test.c ${bracket_items})
target_link_libraries(bracket_walk_test PRIVATE blinky_grammars)
# Small cases, over an editor.
set(bracket_world tests/language/bracket_world.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(bracket_lead_test tests/language/bracket_lead_test.c ${bracket_world})
target_link_libraries(bracket_lead_test PRIVATE blinky_grammars)
blinky_test(bracket_pairs_test tests/language/bracket_pairs_test.c ${bracket_world})
target_link_libraries(bracket_pairs_test PRIVATE blinky_grammars)
blinky_test(bracket_typing_test tests/language/bracket_typing_test.c ${bracket_world})
target_link_libraries(bracket_typing_test PRIVATE blinky_grammars)
blinky_test(bracket_guides_test tests/language/bracket_guides_test.c ${bracket_world})
target_link_libraries(bracket_guides_test PRIVATE blinky_grammars)
blinky_test(bracket_match_test tests/language/bracket_match_test.c ${bracket_world})
target_link_libraries(bracket_match_test PRIVATE blinky_grammars)
blinky_test_split(bracket_match_test 8)
blinky_test(block_at_test tests/language/block_at_test.c ${bracket_world})
target_link_libraries(block_at_test PRIVATE blinky_grammars)
blinky_test(grow_ranges_test tests/language/grow_ranges_test.c ${bracket_world})
target_link_libraries(grow_ranges_test PRIVATE blinky_grammars)
blinky_test(grow_test tests/language/grow_test.c ${bracket_world})
target_link_libraries(grow_test PRIVATE blinky_grammars)
blinky_test(bracket_find_test tests/language/bracket_find_test.c tests/language/bracket_model.c
  tests/text/line_edits.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
target_link_libraries(bracket_find_test PRIVATE blinky_grammars)
blinky_test(bracket_kinds_test tests/rules/bracket_kinds_test.c tests/text/app.c)
target_link_libraries(bracket_kinds_test PRIVATE blinky_grammars)
blinky_test(closing_test tests/edit/closing_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(pair_at_test tests/edit/pair_at_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
target_link_libraries(pair_at_test PRIVATE blinky_grammars)
blinky_test(paste_test tests/edit/paste_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(cases_test tests/edit/cases_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(comments_test tests/edit/comments_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(trim_test tests/edit/trim_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(breaks_test tests/text/breaks_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(guess_test tests/text/guess_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c
  tools/json/json.c)
target_include_directories(guess_test PRIVATE tools/json)
blinky_test(drop_test tests/edit/drop_test.c tests/edit/editor_world.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(links_test tests/edit/links_test.c tests/edit/editor_world.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(mark_test tests/edit/mark_test.c tests/edit/editor_world.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(reveals_test tests/edit/reveals_test.c tests/edit/editor_world.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(cursor_lines_test tests/edit/cursor_lines_test.c tests/edit/editor_world.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
blinky_test(value_test tests/edit/value_test.c tests/edit/editor_world.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(next_value_test tests/edit/next_value_test.c)
blinky_test(indentation_test tests/edit/indentation_test.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(lines_test tests/edit/lines_test.c tests/text/app.c tests/text/document_check.c
  tests/text/end_of_line.c tests/base/tree_check.c)
blinky_test(climbs_test tests/edit/climbs_test.c tests/text/app.c)
blinky_test(shift_test tests/edit/shift_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(compose_test tests/edit/compose_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
set(diffs tests/features/diff_check.c tests/text/app.c)
blinky_test(find_test tests/features/find_test.c tests/features/find_model.c
  tests/rules/workshop.c tests/rules/pieces.c tests/text/app.c)
blinky_test(outline_test tests/features/outline_test.c)
blinky_test(problems_test tests/features/problems_test.c)
blinky_test(references_test tests/features/references_test.c)
blinky_test(formatting_test tests/features/formatting_test.c)
blinky_test(hint_labels_test tests/features/hint_labels_test.c)
blinky_test(edit_piece_test tests/features/edit_piece_test.c tests/text/app.c)
blinky_test(edit_boxes_test tests/features/edit_boxes_test.c tests/features/edit_boxes_model.c
  tests/features/edit_scene.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
  tests/base/tree_check.c)
blinky_test(edit_colours_test tests/features/edit_colours_test.c tests/text/app.c)
target_link_libraries(edit_colours_test PRIVATE blinky_grammars)
blinky_test(edit_measure_test tests/features/edit_measure_test.c tests/features/edit_scene.c
  tests/text/app.c)
blinky_test(far_boxes_test tests/features/far_boxes_test.c tests/features/edit_scene.c
  tests/text/app.c)
blinky_test(edit_life_test tests/features/edit_life_test.c)
blinky_test(far_place_test tests/features/far_place_test.c)
blinky_test(places_replay tests/parity/places_replay.c tools/json/json.c)
target_include_directories(places_replay PRIVATE tools/json)
blinky_test(edit_lines_test tests/features/edit_lines_test.c tests/features/edit_lines_model.c
  tests/text/app.c)
blinky_test(edit_look_test tests/features/edit_look_test.c tests/text/app.c)
blinky_test(looks_replay tests/parity/looks_replay.c tools/json/json.c tests/text/app.c)
target_include_directories(looks_replay PRIVATE tools/json)
blinky_test(next_edit_test tests/features/next_edit_test.c tests/text/app.c)
blinky_test(rename_guess_test tests/features/rename_guess_test.c tests/edit/snippet_world.c
  tests/text/app.c)
blinky_test(trigger_letters_test tests/features/trigger_letters_test.c)
blinky_test(actions_test tests/features/actions_test.c tests/text/app.c)
blinky_test(headings_test tests/features/headings_test.c tests/rules/workshop.c
  tests/text/app.c)
blinky_test(ghost_text_test tests/features/ghost_text_test.c tests/text/app.c)
blinky_test(letter_diff_test tests/features/letter_diff_test.c tests/features/letters_model.c)
blinky_test(smaller_edits_test tests/features/smaller_edits_test.c tests/text/app.c)
blinky_test(matches_test tests/features/matches_test.c tests/features/matches_model.c
  tests/text/app.c)
blinky_test(finding_test tests/features/finding_test.c tests/edit/editor_world.c
  tests/text/app.c)
blinky_test(echoes_test tests/features/echoes_test.c tests/edit/editor_world.c tests/text/app.c)
blinky_test(finding_seed_test tests/features/finding_seed_test.c tests/edit/editor_world.c
  tests/text/app.c)
blinky_test(query_test tests/features/query_test.c tests/rules/workshop.c tests/rules/pieces.c
  tests/text/app.c)
blinky_test(replace_test tests/features/replace_test.c tests/rules/pieces.c tests/text/app.c)
blinky_test(diff_test tests/features/diff_test.c tests/features/diff_model.c ${diffs})
blinky_test(diff_long_test tests/features/diff_long_test.c ${diffs})
blinky_test(diff_moves_test tests/features/diff_moves_test.c ${diffs})
set(world tests/features/diff_world.c tests/text/app.c)
blinky_test(diff_side_test tests/features/diff_side_test.c ${world})
blinky_test(diff_lines_test tests/features/diff_lines_test.c ${world})
blinky_test(diff_slice_test tests/features/diff_slice_test.c ${world})
blinky_test(diff_table_test tests/features/diff_table_test.c ${world})
blinky_test(diff_walk_test tests/features/diff_walk_test.c tests/features/walk_model.c ${world})
blinky_test(diff_align_test tests/features/diff_align_test.c ${world})
blinky_test(diff_shift_test tests/features/diff_shift_test.c ${world})
blinky_test(diff_join_test tests/features/diff_join_test.c ${world})
blinky_test(diff_words_test tests/features/diff_words_test.c ${world})
blinky_test(diff_refine_test tests/features/diff_refine_test.c ${world})
target_link_libraries(diff_join_test PRIVATE m) # Its formula is compared with `pow`.
blinky_test(completion_text_test tests/features/completion_text_test.c)
blinky_test(completion_list_test tests/features/completion_list_test.c)
blinky_test(completion_order_test tests/features/completion_order_test.c)
blinky_test(completion_model_test tests/features/completion_model_test.c
  tests/features/completion_model_slow.c)
blinky_test(completion_picks_test tests/features/completion_picks_test.c)
blinky_test(completion_near_test tests/features/completion_near_test.c tests/text/app.c)
blinky_test(completion_place_test tests/features/completion_place_test.c
  tests/features/completion_world.c tests/text/app.c)
blinky_test(completion_typed_test tests/features/completion_typed_test.c
  tests/features/completion_world.c tests/text/app.c)
blinky_test(signatures_test tests/features/signatures_test.c)
blinky_test(completion_session_test tests/features/completion_session_test.c
  tests/features/completion_world.c tests/text/app.c)
blinky_test(completion_accept_test tests/features/completion_accept_test.c
  tests/features/completion_world.c tests/text/app.c)
blinky_test(completion_test tests/features/completion_test.c tests/features/completion_slow.c
  tests/features/completion_world.c tests/text/app.c)
blinky_test(fuzzy_test tests/features/fuzzy_test.c)
blinky_test(fuzzy_text_test tests/features/fuzzy_text_test.c)
blinky_test(vertical_test tests/view/vertical_test.c tests/view/zone_place.c tools/json/json.c
  tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(vertical_test PRIVATE tools/json)
blinky_test(addresses_test tests/language/addresses_test.c tests/text/app.c)
blinky_test(lookalikes_test tests/language/lookalikes_test.c tests/text/app.c)
blinky_test(tints_test tests/language/tints_test.c tests/text/app.c)
blinky_test(tint_forms_test tests/language/tint_forms_test.c)
blinky_test(tint_write_test tests/language/tint_write_test.c)
blinky_test(sticky_test tests/view/sticky_test.c tests/text/app.c)
blinky_test(scroll_test tests/view/scroll_test.c tools/json/json.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(scroll_test PRIVATE tools/json)
blinky_test(decorations_test tests/view/decorations_test.c tools/json/json.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(decorations_test PRIVATE tools/json)
blinky_test(lanes_test tests/view/lanes_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(layers_test tests/view/layers_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(ruler_test tests/view/ruler_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(row_pieces_test tests/view/row_pieces_test.c tools/json/json.c)
target_include_directories(row_pieces_test PRIVATE tools/json)
blinky_test(folding_test tests/view/folding_test.c tests/language/folds_world.c ${folds})
target_link_libraries(folding_test PRIVATE blinky_grammars)
blinky_test(row_guides_test tests/view/row_guides_test.c tests/language/folds_world.c ${folds})
target_link_libraries(row_guides_test PRIVATE blinky_grammars)
blinky_test(escapes_test tests/view/escapes_test.c tests/text/app.c)
blinky_test(heights_test tests/view/heights_test.c)
blinky_test(hints_test tests/view/hints_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(line_walk_test tests/view/line_walk_test.c tests/view/line_opening.c tools/json/json.c
  tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(line_walk_test PRIVATE tools/json)
blinky_test(long_lines_test tests/view/long_lines_test.c tests/view/line_opening.c
  tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_program(projection_test tests/view/projection_test.c tests/view/projection_model.c
  tests/text/line_edits.c
  tests/view/row_places.c tests/view/line_opening.c tests/view/zone_place.c
  tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c tests/odd.c tests/test.c)
# Its random sessions take long, so each one runs a ninth of them.
foreach(part RANGE 8)
  add_test(NAME projection_test_${part} COMMAND projection_test)
  set_tests_properties(projection_test_${part} PROPERTIES TIMEOUT 60
    ENVIRONMENT "BLINKY_TEST_PART=${part}/9;${sanitizer_environment}")
endforeach()
set(recorded tests/view/recorded_rows.c tools/json/json.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
blinky_test(row_text_test tests/view/row_text_test.c ${recorded})
target_include_directories(row_text_test PRIVATE tools/json)
blinky_test(row_marks_test tests/view/row_marks_test.c ${recorded})
target_include_directories(row_marks_test PRIVATE tools/json)
blinky_test(bracket_looks_test tests/view/bracket_looks_test.c tests/text/app.c)
target_link_libraries(bracket_looks_test PRIVATE blinky_grammars)
blinky_test(frame_test tests/view/frame_test.c tests/view/frame_found.c tests/view/frame_model.c
  tests/text/line_edits.c
  tests/view/zone_place.c
  tests/view/model_counts.c tests/view/model_fonts.c tests/view/spans_check.c ${recorded})
target_include_directories(frame_test PRIVATE tools/json)
target_link_libraries(frame_test PRIVATE blinky_grammars)
blinky_test_split(frame_test 2)
blinky_test(spans_test tests/view/spans_test.c tests/view/spans_model.c tests/view/spans_check.c
  tests/base/tree_check.c)
blinky_test(widths_test tests/view/widths_test.c)
blinky_test(wrap_column_test tests/view/wrap_column_test.c)
blinky_test(near_test tests/view/near_test.c tests/text/app.c)
blinky_test(reader_page_test tests/view/reader_page_test.c tools/json/json.c tests/text/app.c)
target_include_directories(reader_page_test PRIVATE tools/json)
blinky_test(row_order_test tests/view/row_order_test.c tests/view/row_order_model.c
  tests/base/bidi_model.c tests/text/app.c)
blinky_test_split(row_order_test 4)
blinky_test(showing_test tests/view/showing_test.c tests/text/app.c)
blinky_test(wrapping_test tests/view/wrapping_test.c tools/json/json.c)
target_include_directories(wrapping_test PRIVATE tools/json)
blinky_test(cursor_rows_test tests/view/cursor_rows_test.c tests/view/cursor_rows_model.c
  tests/view/model_counts.c tools/json/json.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_include_directories(cursor_rows_test PRIVATE tools/json)
blinky_test_split(cursor_rows_test 2)
# Nobody runs it here: the 10 million steps of G3.2 take many minutes. Its first lines say how.
blinky_program(view_steps tests/view/view_steps.c tests/view/projection_model.c
  tests/text/line_edits.c
  tests/view/row_places.c tests/view/line_opening.c tests/view/zone_place.c
  tests/view/cursor_rows_model.c tests/view/frame_model.c tests/view/zone_place.c
  tests/view/model_counts.c
  tests/view/model_fonts.c tests/view/spans_check.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c tests/odd.c tests/test.c)
target_link_libraries(view_steps PRIVATE blinky_grammars)
blinky_test(line_rows_test tests/view/line_rows_test.c tests/view/row_places.c tools/json/json.c)
target_include_directories(line_rows_test PRIVATE tools/json)
blinky_test(words_test tests/edit/words_test.c tests/text/app.c tests/text/document_check.c
  tests/base/tree_check.c)
blinky_test(occurrences_test tests/edit/occurrences_test.c tests/text/app.c
  tests/text/document_check.c tests/base/tree_check.c)
target_link_libraries(brackets_test PRIVATE blinky_grammars)
target_link_libraries(brackets_kept_test PRIVATE blinky_grammars)
target_link_libraries(closing_test PRIVATE blinky_grammars)
target_link_libraries(tokens_test PRIVATE blinky_grammars)
target_link_libraries(colours_test PRIVATE blinky_grammars)
target_link_libraries(indentation_test PRIVATE blinky_grammars)
target_link_libraries(climbs_test PRIVATE blinky_grammars)
target_link_libraries(comments_test PRIVATE blinky_grammars)
blinky_test(case_text_test tests/edit/case_text_test.c)
blinky_test(snippet_test tests/edit/snippet_test.c tests/edit/snippet_room.c
  tests/edit/snippet_template.c)
blinky_test(snippet_change_test tests/edit/snippet_change_test.c tests/edit/snippet_room.c
  tests/edit/snippet_template.c)
blinky_test(snippet_parse_test tests/edit/snippet_parse_test.c tests/edit/snippet_room.c
  tests/edit/snippet_template.c)
blinky_test(snippet_template_test tests/edit/snippet_template_test.c tests/edit/snippet_room.c
  tests/edit/snippet_template.c)
blinky_test(path_name_test tests/edit/path_name_test.c)
set(snippets tests/edit/snippet_room.c tests/edit/snippet_template.c tests/edit/snippet_world.c
  tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
blinky_test(snippet_variables_test tests/edit/snippet_variables_test.c ${snippets})
blinky_test(snippet_insert_test tests/edit/snippet_insert_test.c ${snippets})
blinky_test(snippet_session_test tests/edit/snippet_session_test.c ${snippets})
blinky_test(snippets_test tests/edit/snippets_test.c ${snippets})
blinky_test(word_at_test tests/edit/word_at_test.c ${snippets})
blinky_test(hint_place_test tests/edit/hint_place_test.c ${snippets})
foreach(test snippet_variables_test snippet_insert_test snippet_session_test snippets_test
        word_at_test hint_place_test)
  target_link_libraries(${test} PRIVATE blinky_grammars)
endforeach()
blinky_test(undo_test tests/edit/undo_test.c)
blinky_test(cursor_undo_test tests/edit/cursor_undo_test.c)
set(app tests/text/app.c tests/text/document_check.c tests/base/tree_check.c)
blinky_test(anchors_test tests/text/anchors_test.c tests/text/marker.c ${app})
blinky_test(append_test tests/text/append_test.c ${app})
blinky_test(author_test tests/text/author_test.c tests/text/keeper.c tests/text/line_edits.c
  ${app})
blinky_test(blocks_test tests/text/blocks_test.c)
blinky_test(document_test tests/text/document_test.c ${app})
blinky_test(edit_test tests/text/edit_test.c tests/text/document_model.c
  tests/text/document_found.c tests/text/end_of_line.c ${app})
blinky_test(followers_test tests/text/followers_test.c ${app})
blinky_test(growers_test tests/text/growers_test.c tests/text/app.c)
blinky_test(graphemes_test tests/text/graphemes_test.c tests/text/spelled.c ${app})
blinky_test(history_test tests/text/history_test.c)
blinky_test(language_test tests/rules/language_test.c tests/parity/grammar_record.c tools/json/json.c
  ${colours})
target_include_directories(language_test PRIVATE tools/json)
blinky_test(lexer_test tests/rules/lexer_test.c ${colours})
blinky_test(lexer_cut_test tests/rules/lexer_cut_test.c ${colours})
blinky_test(lexer_line_test tests/rules/lexer_line_test.c tools/json/json.c ${colours})
target_include_directories(lexer_line_test PRIVATE tools/json)
blinky_test(lexer_text_test tests/rules/lexer_text_test.c ${colours})
blinky_test(hostile_test tests/rules/hostile_test.c ${colours})
foreach(name IN ITEMS grammar_test grammar_data_test language_test lexer_test lexer_cut_test
        lexer_line_test lexer_text_test
        hostile_test)
  target_link_libraries(${name} PRIVATE blinky_grammars)
endforeach()
blinky_test(keys_test tests/text/keys_test.c ${app})
blinky_test(letters_test tests/text/letters_test.c tests/text/spelled.c ${app})
blinky_test(marks_test tests/text/marks_test.c tests/text/marks_model.c tests/text/marker.c
  tools/json/json.c ${app})
target_include_directories(marks_test PRIVATE tools/json)
blinky_test(names_test tests/rules/names_test.c)
blinky_test(pattern_build_test tests/rules/pattern_build_test.c tests/rules/workshop.c)
blinky_test(pattern_hint_test tests/rules/pattern_hint_test.c tests/rules/workshop.c)
blinky_test(pattern_match_test tests/rules/pattern_match_test.c tests/rules/workshop.c
  tests/rules/pieces.c tools/json/json.c ${app})
target_include_directories(pattern_match_test PRIVATE tools/json)
blinky_test(pattern_parse_test tests/rules/pattern_parse_test.c tests/rules/workshop.c)
blinky_test(pattern_set_test tests/rules/pattern_set_test.c)
blinky_test(positions_test tests/text/positions_test.c ${app})
blinky_test(reader_test tests/text/reader_test.c ${app})
blinky_test(recovery_test tests/text/recovery_test.c ${app})
blinky_test(room_test tests/text/room_test.c ${app})
blinky_test(room_undo_test tests/text/room_undo_test.c ${app})
blinky_test(saving_test tests/text/saving_test.c ${app})
blinky_test(search_repeat_test tests/text/search_repeat_test.c ${app})
blinky_test(search_test tests/text/search_test.c ${app})
blinky_test(snapshot_test tests/text/snapshot_test.c ${app})
blinky_test(source_test tests/text/source_test.c)

blinky_test(json_test tests/tools/json_test.c tools/json/json.c)
target_include_directories(json_test PRIVATE tools/json)
