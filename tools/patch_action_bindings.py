"""Action categories and mouse-button rebinding for the pinned frontend.

The original N64/profile keys remain intact. New keys receive defaults when an
older controls.json is loaded. Reapplying this script is safe.
"""
from pathlib import Path
import re

root = Path(__file__).resolve().parent.parent
frontend = root / "lib/RecompFrontend"

def patch(relative, old, new, marker):
    path = frontend / relative
    source = path.read_text()
    if marker in source:
        return
    if source.count(old) != 1:
        raise SystemExit(f"Action bindings anchor changed: {relative}: {old[:60]}")
    path.write_text(source.replace(old, new, 1))

actions = re.findall(r'^BH_ACTION\((\w+), (\w+), "([^"]+)"',
                     (root / "include/bh/action_bindings.inc").read_text(), re.M)
macro = '    // bh: context-specific actions, appended to preserve original enum values.\n'
macro += '    #define DEFINE_BH_INPUTS() \\\n'
macro += '\n'.join(f'        DEFINE_INPUT(BH_{key}, 0, "{label}") \\' for key, _, label in actions) + '\n\n'
# Refresh the generated declaration when the port's action schema changes.
types = frontend / 'recompinput/include/recompinput/input_types.h'
source = types.read_text()
if 'DEFINE_BH_INPUTS' in source:
    start = source.index('    // bh: context-specific actions')
    end = source.index('    #define DEFINE_ALL_INPUTS()', start)
    refreshed = source[:start] + macro + source[end:]
    if refreshed != source:
        types.write_text(refreshed)
patch('recompinput/include/recompinput/input_types.h', '    #define DEFINE_ALL_INPUTS()',
      macro + '    #define DEFINE_ALL_INPUTS()', 'DEFINE_BH_INPUTS')
patch('recompinput/include/recompinput/input_types.h', '        DEFINE_RECOMP_UI_INPUTS()\n',
      '        DEFINE_RECOMP_UI_INPUTS() \\\n        DEFINE_BH_INPUTS()\n', 'DEFINE_RECOMP_UI_INPUTS() \\\n        DEFINE_BH_INPUTS()')

patch('recompinput/src/input_types.cpp', '    case InputType::Keyboard:\n        return keyboard_input_to_string',
      '''    case InputType::Mouse: // bh: readable mouse bindings
        switch (input_id) {
        case SDL_BUTTON_LEFT: return "LMB";
        case SDL_BUTTON_RIGHT: return "RMB";
        case SDL_BUTTON_MIDDLE: return "MMB";
        case SDL_BUTTON_X1: return "Mouse 4";
        case SDL_BUTTON_X2: return "Mouse 5";
        default: return "Mouse " + std::to_string(input_id);
        }
    case InputType::Keyboard:
        return keyboard_input_to_string''', 'bh: readable mouse bindings')
# Upgrade an earlier application of this patch without duplicating the case.
path = frontend / 'recompinput/src/input_types.cpp'
source = path.read_text()
updated = source.replace('return "Mouse Left";', 'return "LMB";').replace('return "Mouse Right";', 'return "RMB";').replace('return "Mouse Middle";', 'return "MMB";')
if updated != source:
    path.write_text(updated)
patch('recompinput/src/input_events.cpp', '    case SDL_EventType::SDL_MOUSEMOTION:',
      '''    case SDL_EventType::SDL_MOUSEBUTTONDOWN: // bh: bind mouse buttons in keyboard profiles
        if (binding::is_binding() && binding::get_scanning_device() == InputDevice::Keyboard) {
            binding::set_scanned_input({InputType::Mouse, event->button.button});
        } else {
            queue_if_enabled(event);
        }
        break;
    case SDL_EventType::SDL_MOUSEMOTION:''', 'bh: bind mouse buttons')

# The port samples mouse buttons alongside its capture state; library support
# is also provided for menu actions and any legacy mouse binding.
patch('recompinput/src/input_state.cpp', '    int numkeys = 0;',
      '    int numkeys = 0;\n    std::atomic_uint32_t mouse_buttons{0}; // bh: sampled on window thread', 'bh: sampled on window thread')
patch('recompinput/src/input_state.cpp', '    InputState.keymod = SDL_GetModState();',
      '    InputState.keymod = SDL_GetModState();\n    InputState.mouse_buttons = SDL_GetMouseState(nullptr, nullptr);', 'InputState.mouse_buttons = SDL_GetMouseState')
patch('recompinput/src/input_state.cpp', '        // TODO mouse support\n        return 0.0f;',
      '        return field.input_id > 0 && field.input_id <= 5 && (InputState.mouse_buttons.load() & SDL_BUTTON(field.input_id)) ? 1.0f : 0.0f;', 'SDL_BUTTON(field.input_id)) ? 1.0f')
patch('recompinput/src/input_state.cpp', '        // TODO mouse support\n        return false;',
      '        return field.input_id > 0 && field.input_id <= 5 && (InputState.mouse_buttons.load() & SDL_BUTTON(field.input_id));', 'SDL_BUTTON(field.input_id));')

header = 'recompui/src/config/ui_config_page_controls.h'
patch(header, '    bool single_player_show_keyboard_mappings = false;',
      '    bool single_player_show_keyboard_mappings = true;\n    int bh_category = 0;', 'int bh_category')
source = 'recompui/src/config/ui_config_page_controls.cpp'
patch(source, '        hide_header();\n        return;', '''        // bh: control context selector, shared by keyboard/mouse and controller
        add_header();
        auto context = get_current_context();
        auto left = header->get_left();
        left->clear_children();
        std::vector<SelectOption> categories{
            {"On Foot", "0"}, {"In-Vehicle / Ground", "1"}, {"In-Vehicle / Boats", "2"},
            {"In-Vehicle / Helicopters", "3"}, {"In-Vehicle / Aircraft", "4"},
            {"In-Vehicle / Alpha One", "5"}, {"Menus / Original N64", "6"}};
        auto select = context.create_element<Select>(left, categories, std::to_string(bh_category));
        select->add_change_callback([this](SelectOption&, int index) {
            bh_category = index;
            force_update();
        });
        return;''', 'bh: control context selector')
patch(source, '        auto select = context.create_element<Select>(left, categories, std::to_string(bh_category));',
      '        auto select = context.create_element<Select>(left, categories, std::to_string(bh_category));\n        select->set_width(560); // bh: fit the full vehicle category name',
      'bh: fit the full vehicle category name')
patch(source, '        if (recompinput::get_game_input_disabled(input)) {', '''        const std::string& key = recompinput::get_game_input_enum_name(input);
        const char* groups[] = {"BH_Foot_", "BH_Ground_", "BH_Boat_", "BH_Helicopter_", "BH_Aircraft_", "BH_Alpha_"};
        const bool in_category = bh_category < 6 ? key.starts_with(groups[bh_category]) : !key.starts_with("BH_");
        if (!in_category || recompinput::get_game_input_disabled(input)) {''', 'const bool in_category')
patch(source, '        auto reset_to_defaults_button = context.create_element<Button>(footer_right, "Reset to defaults", ButtonStyle::Warning);',
      '        auto reset_to_defaults_button = context.create_element<Button>(footer_right, "Reset category", ButtonStyle::Warning);', '"Reset category"')
patch(source, '            recompinput::profiles::reset_profile_bindings(this->selected_profile_index, this->get_player_input_device());',
      '''            // bh: reset only the visible category on the selected device
            for (auto* ctx : game_input_sections.get_all_contexts())
                recompinput::profiles::reset_input_binding(selected_profile_index, get_player_input_device(), ctx->input_id);''', 'bh: reset only the visible category')
# Keep keyboard menu bindings visible. Upgrade the earlier conditional patch too.
path = frontend / source
text = path.read_text()
for condition in ['get_player_input_device() == recompinput::InputDevice::Keyboard',
                  'false']:
    pattern = r'        if \(wrapper->is_menu\) \{\n            if \(' + re.escape(condition) + r'\) \{[^\n]*\n                wrapper->display_hide\(\);\n            \} else \{\n                wrapper->display_show\(\);\n            \}\n            break;\n        \}'
    text = re.sub(pattern, '        if (wrapper->is_menu) {\n            wrapper->display_show(); // bh: keyboard menu bindings are editable too\n            break;\n        }', text)
if text != path.read_text():
    path.write_text(text)
print(f"Action bindings patch ready ({len(actions)} actions)")

# bh: indoor prototype category, also upgrade an already-patched HD frontend.
path = frontend / 'recompui/src/config/ui_config_page_controls.cpp'
text = path.read_text()
text = text.replace('{"In-Vehicle / Alpha One", "5"}, {"Menus / Original N64", "6"}',
                    '{"In-Vehicle / Alpha One", "5"}, {"Indoor Controls", "6"}, {"Menus / Original N64", "7"}')
text = text.replace('"BH_Aircraft_", "BH_Alpha_"}', '"BH_Aircraft_", "BH_Alpha_", "BH_Indoor_"}')
text = text.replace('bh_category < 6 ?', 'bh_category < 7 ?')
if text != path.read_text():
    path.write_text(text)
