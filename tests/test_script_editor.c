#include <assert.h>
#include <string.h>
#include <stdlib.h>

#include "script_editor_model.h"
#include <henka/memory.h>

static void test_editor_model_preserves_structure_and_moves_caret(void)
{
    static const char source[] =
        "fn OnUpdate() {\n"
        "    i32 value = 1;\n"
        "}\n";
    sandbox3d_script_editor_model* model = NULL;
    const char* text = NULL;
    size_t text_size = 0U;
    size_t line_two_offset = strlen("fn OnUpdate() {\n");

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_HENKASCRIPT, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, strlen(source)) == HENKA_SUCCESS);
    assert(!sandbox3d_script_editor_model_is_dirty(model));
    assert(sandbox3d_script_editor_model_set_caret_offset(
               model, line_two_offset + 4U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_get_caret_line(model) == 2U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 5U);
    assert(sandbox3d_script_editor_model_move_vertical(model, 1) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_get_caret_line(model) == 3U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 2U);
    assert(sandbox3d_script_editor_model_get_source(
               model, &text, &text_size) == HENKA_SUCCESS);
    assert(text_size == strlen(source));
    assert(memcmp(text, source, text_size) == 0);
    sandbox3d_script_editor_model_destroy(model);
}

static void test_editor_model_stages_invalid_text_and_reverts(void)
{
    static const char source[] =
        "fn OnUpdate() {\n"
        "    i32 value = 1;\n"
        "}\n";
    static const char replacement[] = "fn OnUpdate() {";
    sandbox3d_script_editor_model* model = NULL;
    henka_script_source_diagnostic diagnostic;
    const char* text = NULL;
    size_t text_size = 0U;

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_HENKASCRIPT, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, strlen(source)) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_selection(
               model, 0U, strlen(source)) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_replace_selection(
               model, replacement, strlen(replacement)) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_is_dirty(model));
    memset(&diagnostic, 0, sizeof(diagnostic));
    assert(sandbox3d_script_editor_model_validate(
               model, &diagnostic) != HENKA_SUCCESS);
    assert(diagnostic.line > 0U && diagnostic.message[0] != '\0');
    assert(diagnostic.has_byte_range &&
           diagnostic.byte_offset == strlen(replacement) && diagnostic.byte_length == 0U);
    assert(sandbox3d_script_editor_model_revert(model) == HENKA_SUCCESS);
    assert(!sandbox3d_script_editor_model_is_dirty(model));
    assert(sandbox3d_script_editor_model_get_source(
               model, &text, &text_size) == HENKA_SUCCESS);
    assert(text_size == strlen(source));
    assert(memcmp(text, source, text_size) == 0);
    sandbox3d_script_editor_model_destroy(model);
}

static void test_dirty_source_rejects_replacement_without_losing_state(void)
{
    static const char source[] = "fn OnUpdate() { }\n";
    static const char edit[] = "fn OnUpdate() { let keep = 1; }\n";
    static const char replacement[] = "fn OnUpdate() { let other = 2; }\n";
    sandbox3d_script_editor_model* model = NULL;
    const char* loaded = NULL;
    const char* asset_path = NULL;
    size_t loaded_size = 0U;

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_HENKASCRIPT, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, sizeof(source) - 1U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_selection(
               model, 0U, sizeof(source) - 1U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_replace_selection(
               model, edit, sizeof(edit) - 1U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_is_dirty(model));

    assert(sandbox3d_script_editor_model_load_text(
               model, replacement, sizeof(replacement) - 1U) ==
           HENKA_ERROR_INVALID_STATE);
    assert(sandbox3d_script_editor_model_get_source(
               model, &loaded, &loaded_size) == HENKA_SUCCESS);
    assert(loaded_size == sizeof(edit) - 1U);
    assert(memcmp(loaded, edit, loaded_size) == 0);
    assert(sandbox3d_script_editor_model_is_dirty(model));
    assert(sandbox3d_script_editor_model_get_caret_offset(model) ==
           sizeof(edit) - 1U);
    asset_path = sandbox3d_script_editor_model_get_asset_path(model);
    assert(asset_path != NULL && asset_path[0] == '\0');

    /* A dirty buffer must reject a context switch before touching the source
     * filesystem, even when the requested asset is unavailable. */
    assert(sandbox3d_script_editor_model_load_asset(
               model, "missing-project-root", "scripts/other.hks") ==
           HENKA_ERROR_INVALID_STATE);
    assert(sandbox3d_script_editor_model_get_source(
               model, &loaded, &loaded_size) == HENKA_SUCCESS);
    assert(loaded_size == sizeof(edit) - 1U);
    assert(memcmp(loaded, edit, loaded_size) == 0);
    assert(sandbox3d_script_editor_model_is_dirty(model));
    assert(strcmp(sandbox3d_script_editor_model_get_asset_path(model), "") == 0);
    sandbox3d_script_editor_model_destroy(model);
}

static void test_editor_model_rejects_play_mutation(void)
{
    static const char source[] = "fn OnUpdate() { }\n";
    static const char replacement[] = "fn OnStop() { }\n";
    sandbox3d_script_editor_model* model = NULL;
    const char* text = NULL;
    size_t text_size = 0U;

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_HENKASCRIPT, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, strlen(source)) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_play_active(model, true) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_selection(
               model, 0U, strlen(source)) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_replace_selection(
               model, replacement, strlen(replacement)) == HENKA_ERROR_INVALID_ARGUMENT);
    assert(sandbox3d_script_editor_model_get_source(
               model, &text, &text_size) == HENKA_SUCCESS);
    assert(text_size == strlen(source));
    assert(memcmp(text, source, text_size) == 0);
    sandbox3d_script_editor_model_destroy(model);
}

static void test_editor_model_focus_and_position_are_bounded(void)
{
    static const char source[] = "one\n  two\n";
    sandbox3d_script_editor_model* model = NULL;

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_LUA, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, strlen(source)) == HENKA_SUCCESS);
    assert(!sandbox3d_script_editor_model_is_focused(model));
    assert(sandbox3d_script_editor_model_set_focused(model, true) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_is_focused(model));
    assert(sandbox3d_script_editor_model_set_caret_position(model, 1U, 99U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_get_caret_line(model) == 2U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 6U);
    assert(strcmp(
               sandbox3d_script_editor_model_get_asset_path(model), "") == 0);
    sandbox3d_script_editor_model_destroy(model);
}

static void test_editor_model_crlf_lines_exclude_terminator_from_columns(void)
{
    static const char source[] = "a\r\nbc\r\n";
    sandbox3d_script_editor_model* model = NULL;
    const size_t second_line_offset = 3U;
    const char* loaded_source = NULL;
    size_t loaded_source_size = 0U;
    size_t line_offset = 0U;
    size_t line_length = 0U;

    assert(sandbox3d_script_editor_model_get_line_span(
        source,
        sizeof(source) - 1U,
        0U,
        &line_offset,
        &line_length));
    assert(line_offset == 0U);
    assert(line_length == 1U);
    assert(sandbox3d_script_editor_model_get_line_span(
        source,
        sizeof(source) - 1U,
        1U,
        &line_offset,
        &line_length));
    assert(line_offset == second_line_offset);
    assert(line_length == 2U);

    assert(sandbox3d_script_editor_model_create(
               HENKA_SCRIPT_LANGUAGE_LUA, &model) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(
               model, source, sizeof(source) - 1U) == HENKA_SUCCESS);

    /* The visible end of the first line is before CR, while source offsets
     * continue to count both bytes of the original CRLF sequence. */
    assert(sandbox3d_script_editor_model_set_caret_position(
               model, 0U, 99U) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_get_caret_offset(model) == 1U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 2U);

    assert(sandbox3d_script_editor_model_set_caret_offset(model, 2U) == HENKA_SUCCESS);
    /* An offset between CR and LF remains on the visible end of line one. */
    assert(sandbox3d_script_editor_model_get_caret_line(model) == 1U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 2U);
    assert(sandbox3d_script_editor_model_move_vertical(model, 1) == HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_get_caret_offset(model) ==
           second_line_offset + 1U);
    assert(sandbox3d_script_editor_model_get_caret_column(model) == 2U);
    assert(sandbox3d_script_editor_model_get_source(
        model,
        &loaded_source,
        &loaded_source_size) == HENKA_SUCCESS);
    assert(loaded_source_size == sizeof(source) - 1U);
    assert(memcmp(loaded_source, source, loaded_source_size) == 0);

    sandbox3d_script_editor_model_destroy(model);
}

static void test_indent_capacity_and_exact_termination(void)
{
    char buffer[7];
    memset(buffer, 'X', sizeof(buffer));
    assert(sandbox3d_script_editor_model_indent_text(1U,buffer,5U)==0U);
    assert(buffer[0]=='\0' && buffer[5]=='X' && buffer[6]=='X');
    assert(sandbox3d_script_editor_model_indent_text(1U,buffer,6U)==5U);
    assert(strcmp(buffer,"\n    ")==0 && buffer[6]=='X');
    assert(sandbox3d_script_editor_model_indent_text(0U,buffer,1U)==0U);
    assert(sandbox3d_script_editor_model_indent_text(0U,buffer,2U)==1U);
    assert(strcmp(buffer,"\n")==0);
    assert(sandbox3d_script_editor_model_indent_text(UINT32_MAX,buffer,sizeof(buffer))==0U);
    assert(buffer[0]=='\0' && buffer[6]=='X');
}

static void assert_editor_text(sandbox3d_script_editor_model* model,const char* expected)
{
    const char* actual=NULL;
    size_t size=0U;
    assert(sandbox3d_script_editor_model_get_source(model,&actual,&size)==HENKA_SUCCESS);
    assert(size==strlen(expected) && memcmp(actual,expected,size)==0);
}

static void test_newline_dedents_at_current_closing_token(void)
{
    const char* sources[]={"fn OnUpdate() {}","function OnUpdate() end"};
    const char* expected[]={"fn OnUpdate() {\n}","function OnUpdate() \nend"};
    const henka_script_language languages[]={HENKA_SCRIPT_LANGUAGE_HENKASCRIPT,HENKA_SCRIPT_LANGUAGE_LUA};
    for (size_t i=0;i<2U;++i)
    {
        sandbox3d_script_editor_model* model=NULL;
        const size_t offset=strlen(sources[i])-(i==0U ? 1U : 3U);
        assert(sandbox3d_script_editor_model_create(languages[i],&model)==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_load_text(model,sources[i],strlen(sources[i]))==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_set_caret_offset(model,offset)==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_insert_newline(model)==HENKA_SUCCESS);
        assert_editor_text(model,expected[i]);
        assert(sandbox3d_script_editor_model_get_caret_offset(model)==offset+1U);
        sandbox3d_script_editor_model_destroy(model);
    }
}

static void test_newline_lexes_text_inserted_in_same_frame(void)
{
    const char* sources[]={"fn OnUpdate()","function OnUpdate()"};
    const char* typed[]={" {","\nif true then"};
    const char* expected[]={"fn OnUpdate() {\n    ","function OnUpdate()\nif true then\n        "};
    const henka_script_language languages[]={HENKA_SCRIPT_LANGUAGE_HENKASCRIPT,HENKA_SCRIPT_LANGUAGE_LUA};
    for (size_t i=0;i<2U;++i)
    {
        sandbox3d_script_editor_model* model=NULL;
        assert(sandbox3d_script_editor_model_create(languages[i],&model)==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_load_text(model,sources[i],strlen(sources[i]))==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_set_caret_offset(model,strlen(sources[i]))==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_replace_selection(model,typed[i],strlen(typed[i]))==HENKA_SUCCESS);
        assert(sandbox3d_script_editor_model_insert_newline(model)==HENKA_SUCCESS);
        assert_editor_text(model,expected[i]);
        assert(sandbox3d_script_editor_model_get_caret_offset(model)==strlen(expected[i]));
        sandbox3d_script_editor_model_destroy(model);
    }
}

static void test_backspace_selection_utf8_and_crlf(void)
{
    const char* source="a\xC3\xA9" "b\r\nc";
    sandbox3d_script_editor_model* model=NULL;
    assert(sandbox3d_script_editor_model_create(HENKA_SCRIPT_LANGUAGE_LUA,&model)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(model,source,strlen(source))==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_backspace(model)==HENKA_SUCCESS);
    assert_editor_text(model,source);
    assert(!sandbox3d_script_editor_model_is_dirty(model));
    /* A reversed nonempty range, including one complete multibyte character. */
    assert(sandbox3d_script_editor_model_set_selection(model,4U,1U)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_backspace(model)==HENKA_SUCCESS);
    assert_editor_text(model,"a\r\nc");
    assert(sandbox3d_script_editor_model_get_caret_offset(model)==1U);
    assert(sandbox3d_script_editor_model_revert(model)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_caret_offset(model,3U)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_backspace(model)==HENKA_SUCCESS);
    assert_editor_text(model,"ab\r\nc");
    assert(sandbox3d_script_editor_model_set_caret_offset(model,4U)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_backspace(model)==HENKA_SUCCESS);
    assert_editor_text(model,"abc");
    assert(sandbox3d_script_editor_model_get_caret_offset(model)==2U);
    assert(sandbox3d_script_editor_model_set_play_active(model,true)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_backspace(model)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(sandbox3d_script_editor_model_insert_newline(model)==HENKA_ERROR_INVALID_ARGUMENT);
    assert_editor_text(model,"abc");
    sandbox3d_script_editor_model_destroy(model);
}

static void test_newline_lex_error_retains_plain_newline(void)
{
    const char* source="--[[ unfinished";
    sandbox3d_script_editor_model* model=NULL;
    assert(sandbox3d_script_editor_model_create(HENKA_SCRIPT_LANGUAGE_LUA,&model)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(model,source,strlen(source))==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_caret_offset(model,strlen(source))==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_insert_newline(model)==HENKA_SUCCESS);
    assert_editor_text(model,"--[[ unfinished\n");
    sandbox3d_script_editor_model_destroy(model);
}

static void test_newline_capacity_rejection_preserves_source_and_caret(void)
{
    char* source=malloc(HENKA_HKS_MAX_SOURCE_BYTES+1U);
    assert(source!=NULL);
    memset(source,' ',HENKA_HKS_MAX_SOURCE_BYTES);
    source[HENKA_HKS_MAX_SOURCE_BYTES]='\0';
    sandbox3d_script_editor_model* model=NULL;
    assert(sandbox3d_script_editor_model_create(HENKA_SCRIPT_LANGUAGE_HENKASCRIPT,&model)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_load_text(model,source,HENKA_HKS_MAX_SOURCE_BYTES)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_set_caret_offset(model,HENKA_HKS_MAX_SOURCE_BYTES)==HENKA_SUCCESS);
    assert(sandbox3d_script_editor_model_insert_newline(model)==HENKA_ERROR_LIMIT);
    assert(!sandbox3d_script_editor_model_is_dirty(model));
    assert(sandbox3d_script_editor_model_get_caret_offset(model)==HENKA_HKS_MAX_SOURCE_BYTES);
    assert_editor_text(model,source);
    sandbox3d_script_editor_model_destroy(model);
    free(source);
}

int main(void)
{
    const size_t allocation_baseline=henka_memory_get_allocation_count();
    test_indent_capacity_and_exact_termination();
    test_newline_dedents_at_current_closing_token();
    test_newline_lexes_text_inserted_in_same_frame();
    test_backspace_selection_utf8_and_crlf();
    test_newline_lex_error_retains_plain_newline();
    test_newline_capacity_rejection_preserves_source_and_caret();
    test_editor_model_preserves_structure_and_moves_caret();
    test_editor_model_stages_invalid_text_and_reverts();
    test_dirty_source_rejects_replacement_without_losing_state();
    test_editor_model_rejects_play_mutation();
    test_editor_model_focus_and_position_are_bounded();
    test_editor_model_crlf_lines_exclude_terminator_from_columns();
    assert(henka_memory_get_allocation_count()==allocation_baseline);
    return 0;
}
