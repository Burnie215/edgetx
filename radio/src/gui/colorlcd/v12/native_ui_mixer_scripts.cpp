/* HelloRadio V12 mixer script settings. GPLv2 or later. */
#include "native_ui.h"

#include <algorithm>
#include <cstring>

#include "edgetx.h"
#include "gui_common.h"
#include "lua/lua_api.h"
#include "sdcard.h"
#include "strhelpers.h"

namespace {

int scriptInputCount(int slot)
{
  return std::min<int>(scriptInputsOutputs[slot].inputsCount, MAX_SCRIPT_INPUTS);
}

int scriptOutputCount(int slot)
{
  return std::min<int>(scriptInputsOutputs[slot].outputsCount, MAX_SCRIPT_OUTPUTS);
}

int editorRows(int slot)
{
  return 2 + scriptInputCount(slot) + scriptOutputCount(slot);
}

void storeMixerScript()
{
  storageDirty(EE_MODEL);
  storageCheck(true);
}

std::string scriptLabel(int slot) { return "LUA" + std::to_string(slot + 1); }

}  // namespace

void V12NativeUI::openMixerScripts()
{
  screen = Screen::MixerScriptList;
  selection = scroll = 0;
  mixerScriptEditing = false;
  actionMessage.clear();
}

bool V12NativeUI::moveMixerScripts(int direction)
{
  int count = 0;
  switch (screen) {
    case Screen::MixerScriptList: count = MAX_SCRIPTS; break;
    case Screen::MixerScriptEdit:
      if (mixerScriptEditing) {
        const auto& input = scriptInputsOutputs[mixerScriptSlot].inputs[mixerScriptInput];
        mixerScriptDraft = std::clamp<int>(mixerScriptDraft + direction, input.min, input.max);
        return true;
      }
      count = editorRows(mixerScriptSlot);
      break;
    case Screen::MixerScriptChoice: count = mixerScriptChoices.size(); break;
    default: return false;
  }
  v12::ListCursor cursor(selection, scroll, count, visibleRows(screen));
  cursor.move(direction);
  return true;
}

bool V12NativeUI::activateMixerScripts()
{
  if (screen == Screen::MixerScriptList) {
    mixerScriptSlot = selection;
    screen = Screen::MixerScriptEdit;
    selection = scroll = 0;
    return true;
  }
  if (screen != Screen::MixerScriptEdit && screen != Screen::MixerScriptName &&
      screen != Screen::MixerScriptChoice) return false;

  auto& script = g_model.scriptsData[mixerScriptSlot];
  auto& parameters = scriptInputsOutputs[mixerScriptSlot];
  if (screen == Screen::MixerScriptChoice) {
    if (mixerScriptChoiceIsFile) {
      const auto name = selection ? mixerScriptChoices[selection] : "";
      if (name != stringFromNtString(script.file)) {
        clearStruct(script);
        clearStruct(parameters);
        copyToUnTerminated(script.file, name);
        LUA_LOAD_MODEL_SCRIPT(mixerScriptSlot);
        storeMixerScript();
      }
    } else if (mixerScriptInput < scriptInputCount(mixerScriptSlot) &&
               parameters.inputs[mixerScriptInput].type != INPUT_TYPE_VALUE) {
      script.inputs[mixerScriptInput].source = mixerScriptSources[selection];
      storeMixerScript();
    }
    backMixerScripts();
    return true;
  }
  if (screen == Screen::MixerScriptName) {
    copyToUnTerminated(script.name, editBuffer);
    storeMixerScript();
    backMixerScripts();
    return true;
  }

  if (selection == 0) {
    mixerScriptChoices = filesByExtension(SCRIPTS_MIXES_PATH, SCRIPTS_EXT, LEN_SCRIPT_FILENAME);
    mixerScriptChoices.insert(mixerScriptChoices.begin(), "None");
    const auto file = stringFromNtString(script.file);
    const auto found = std::find(mixerScriptChoices.begin(), mixerScriptChoices.end(), file);
    selection = found == mixerScriptChoices.end() ? 0 : found - mixerScriptChoices.begin();
    mixerScriptChoiceIsFile = true;
    screen = Screen::MixerScriptChoice;
  } else if (selection == 1) {
    editBuffer = stringFromNtString(script.name);
    selection = 0;
    screen = Screen::MixerScriptName;
  } else if (selection - 2 < scriptInputCount(mixerScriptSlot)) {
    mixerScriptInput = selection - 2;
    const auto& input = parameters.inputs[mixerScriptInput];
    if (input.type == INPUT_TYPE_VALUE) {
      if (mixerScriptEditing) {
        script.inputs[mixerScriptInput].value = mixerScriptDraft - input.def;
        storeMixerScript();
      } else {
        mixerScriptDraft = std::clamp<int>(script.inputs[mixerScriptInput].value + input.def,
                                          input.min, input.max);
      }
      mixerScriptEditing = !mixerScriptEditing;
    } else {
      mixerScriptChoices.clear();
      mixerScriptSources.clear();
      selection = 0;
      for (int source = MIXSRC_NONE; source <= MIXSRC_LAST_TELEM; ++source) {
        if (!isSourceAvailable(source)) continue;
        if (source == script.inputs[mixerScriptInput].source) selection = mixerScriptSources.size();
        mixerScriptSources.push_back(source);
        mixerScriptChoices.push_back(sourceChoiceText(source));
      }
      mixerScriptChoiceIsFile = false;
      if (!mixerScriptSources.empty()) {
        screen = Screen::MixerScriptChoice;
        beginControlSelection(v12::ControlChoice::Source, mixerScriptSources);
      }
    }
  }
  if (screen == Screen::MixerScriptChoice) scroll = std::max(0, selection - v12::ListMetrics::choices + 1);
  return true;
}

bool V12NativeUI::backMixerScripts()
{
  switch (screen) {
    case Screen::MixerScriptList:
      closeModelPage();
      break;
    case Screen::MixerScriptEdit:
      if (mixerScriptEditing) {
        mixerScriptEditing = false;
      } else {
        screen = Screen::MixerScriptList;
        selection = mixerScriptSlot;
        scroll = std::max(0, selection - visibleRows(screen) + 1);
      }
      break;
    case Screen::MixerScriptChoice: case Screen::MixerScriptName:
      screen = overlayBaseScreen;
      selection = overlayBaseSelection;
      scroll = overlayBaseScroll;
      break;
    default: return false;
  }
  return true;
}

bool V12NativeUI::drawMixerScripts(lv_draw_ctx_t* ctx)
{
  if (screen != Screen::MixerScriptList && screen != Screen::MixerScriptEdit) return false;
  const bool list = screen == Screen::MixerScriptList;
  const int count = list ? MAX_SCRIPTS : editorRows(mixerScriptSlot);
  auto ui = detailPainter(ctx);
  if (list) {
    ui.title("MIXER SCRIPTS", nullptr);
    int running = 0;
    for (int i = 0; i < MAX_SCRIPTS; ++i) {
      const auto& script = g_model.scriptsData[i];
      const auto* runtime = script.file[0] ? &scriptInternalData[running++] : nullptr;
      if (i < scroll || i >= scroll + visibleRows(screen)) continue;
      const auto file = stringFromNtString(script.file);
      const auto name = stringFromNtString(script.name);
      const auto label = scriptLabel(i) + (name.empty() ? "" : " / " + name);
      const auto status = runtime && runtime->state == SCRIPT_SYNTAX_ERROR ? "SCRIPT ERROR" :
                          runtime && runtime->state == SCRIPT_NOFILE ? "MISSING FILE" :
                          file.empty() ? "None" : file;
      ui.valueRow(ui.plainListY(i - scroll), i == selection, label.c_str(), status.c_str(), false, true);
    }
  } else {
    ui.title("MIXER SCRIPT", scriptLabel(mixerScriptSlot).c_str());
    const auto& script = g_model.scriptsData[mixerScriptSlot];
    const auto& params = scriptInputsOutputs[mixerScriptSlot];
    const int inputCount = scriptInputCount(mixerScriptSlot);
    for (int i = 0; i < visibleRows(screen); ++i) {
      const int row = scroll + i;
      if (row >= count) break;
      const int y = ui.plainListY(i);
      if (row < 2) {
        const auto text = row == 0 ? stringFromNtString(script.file) : stringFromNtString(script.name);
        ui.actionRow(y, row == selection, row == 0 ? "Script" : "Name", text.c_str());
      } else if (row - 2 < inputCount) {
        const int index = row - 2;
        const auto& input = params.inputs[index];
        const bool editing = mixerScriptEditing && selection == row;
        const auto text = input.type == INPUT_TYPE_VALUE ?
            std::to_string(editing ? mixerScriptDraft : script.inputs[index].value + input.def) :
            std::string(getSourceString(script.inputs[index].source));
        ui.valueRow(y, row == selection, input.name, text.c_str(), editing);
      } else {
        const int index = row - 2 - inputCount;
        const auto label = std::string(getSourceString(MIXSRC_FIRST_LUA + mixerScriptSlot * MAX_SCRIPT_OUTPUTS + index));
        const auto text = formatNumberAsString(calcRESXto1000(params.outputs[index].value), PREC1);
        ui.valueRow(y, row == selection, label.c_str(), text.c_str());
      }
    }
  }
  ui.footer(mixerScriptEditing ? "EXIT  CANCEL" : "EXIT  BACK",
            mixerScriptEditing ? "ENTER  SAVE" : "ENTER  EDIT");
  return true;
}
