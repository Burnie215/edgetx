/*
 * HelloRadio V12 editor for EdgeTX SD-card themes.
 * License GPLv2 or later, matching EdgeTX.
 */
#include "native_ui.h"

#include <algorithm>
#include <cmath>

#include "native_modal.h"
#include "themes/theme_manager.h"

namespace {
constexpr int metadataCount = 3;
constexpr int colorCount = THEME_COLOR_COUNT - 1;
constexpr int saveRow = metadataCount + colorCount;
constexpr int top = 33;
constexpr int rowHeight = 21;
constexpr int rows = 8;
constexpr const char* metadataNames[] = {"Name", "Author", "Description"};
constexpr const char* metadataTitles[] = {"THEME NAME", "THEME AUTHOR", "THEME DESCRIPTION"};

std::array<int, 3> components(uint16_t rgb, bool hsv)
{
  const auto r = GET_RED(rgb) | ((rgb >> 13) & 7);
  const auto g = GET_GREEN(rgb) | ((rgb >> 9) & 3);
  const auto b = GET_BLUE(rgb) | ((rgb >> 2) & 7);
  if (!hsv) return {r, g, b};
  float h, s, v;
  RGBtoHSV(r, g, b, h, s, v);
  return {int(std::lround(h)) % 360, int(std::lround(s * 100)), int(std::lround(v * 100))};
}

uint16_t initialColor(ThemeFile& file, int i)
{
  const auto* entry = file.getColorEntryByIndex(static_cast<LcdColorIndex>(i));
  return entry ? entry->colorValue : lcdColorTable[i];
}

// FAT path components cannot contain characters used in display names.
std::string themeFolder(const std::string& name)
{
  std::string folder;
  for (const unsigned char ch : name) {
    if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_')
      folder += char(ch);
    else if (ch == ' ')
      folder += '-';
  }
  return folder.substr(0, SD_SCREEN_FILE_LENGTH);
}
}  // namespace

bool V12NativeUI::onSdThemePage() const
{
  return screen >= Screen::SdThemeList && screen <= Screen::SdThemeText;
}

void V12NativeUI::openSdThemes()
{
  auto* library = ThemePersistance::instance();
  library->loadDefaultTheme(true);
  sdThemes = library->getNames();
  screen = Screen::SdThemeList;
  selection = scroll = 0;
  actionMessage.clear();
  v12::ListCursor(selection, scroll, sdThemes.size(), rows).select(library->getThemeIndex());
}

std::vector<V12NativeUI::SdThemeAction> V12NativeUI::sdThemeActions() const
{
  std::vector<SdThemeAction> actions{SdThemeAction::Activate};
  if (sdThemeIndex != 0) actions.push_back(SdThemeAction::Edit);
  actions.push_back(SdThemeAction::Duplicate);
  if (sdThemeIndex != 0 && sdThemeIndex != ThemePersistance::instance()->getThemeIndex())
    actions.push_back(SdThemeAction::Delete);
  return actions;
}

void V12NativeUI::moveSdTheme(int direction)
{
  int count = 0;
  switch (screen) {
    case Screen::SdThemeList: count = sdThemes.size(); break;
    case Screen::SdThemeActions: count = sdThemeActions().size(); break;
    case Screen::SdThemeEditor: count = saveRow + 1; break;
    default: return;
  }
  v12::ListCursor(selection, scroll, count, rows).move(direction);
}

void V12NativeUI::makeSdThemeDraft(bool duplicate)
{
  auto& file = *ThemePersistance::instance()->getThemeByIndex(sdThemeIndex);
  std::string name = file.getName();
  if (duplicate) {
    for (unsigned copy = 1; ; ++copy) {
      const auto suffix = " " + std::to_string(copy);
      auto candidate = name.substr(0, SELECTED_THEME_NAME_LEN - suffix.size()) + suffix;
      if (std::find(sdThemes.begin(), sdThemes.end(), candidate) == sdThemes.end()) {
        name = std::move(candidate);
        break;
      }
    }
  }
  sdThemeMetadata = {name, file.getAuthor(), file.getInfo()};
  sdThemeColors.resize(colorCount);
  for (int i = 0; i < colorCount; ++i) sdThemeColors[i] = initialColor(file, i);
  sdThemeDuplicate = duplicate;
  screen = Screen::SdThemeEditor;
  selection = scroll = 0;
}

void V12NativeUI::importSdTheme()
{
  constexpr int roles[] = {COLOR_THEME_QM_BG_INDEX, COLOR_THEME_PRIMARY3_INDEX,
                           COLOR_THEME_SECONDARY3_INDEX, COLOR_THEME_FOCUS_INDEX};
  static_assert(DIM(roles) == DIM(appearanceColors));
  for (size_t i = 0; i < DIM(roles); ++i) {
    const auto rgb = components(lcdColorTable[roles[i]], false);
    const auto hsv = components(lcdColorTable[roles[i]], true);
    const auto [low, high] = std::minmax_element(rgb.begin(), rgb.end());
    const int sum = *high + *low;
    const int chroma = *high - *low;
    const int range = 255 - std::abs(sum - 255);
    const auto& role = appearanceColors[i];
    v12::theme.*role.values[int(ColorProperty::Hue)] = hsv[0];
    v12::theme.*role.values[int(ColorProperty::Saturation)] =
        range ? (100 * chroma + range / 2) / range : 0;
    v12::theme.*role.values[int(ColorProperty::Brightness)] = (100 * sum + 255) / 510;
  }
  paletteSaveError = !v12::theme.save();
  storageCheck(true);
}

void V12NativeUI::saveSdTheme()
{
  auto* library = ThemePersistance::instance();
  const auto& name = sdThemeMetadata[0];
  const auto folder = themeFolder(name);
  if (name.find_first_not_of(' ') == std::string::npos ||
      (sdThemeDuplicate && folder.empty())) {
    actionMessage = "ENTER A THEME NAME";
    return;
  }
  for (int i = 0; i < int(sdThemes.size()); ++i) {
    if ((sdThemeDuplicate || i != sdThemeIndex) && sdThemes[i] == name) {
      actionMessage = "THEME NAME EXISTS";
      return;
    }
  }

  auto* original = library->getThemeByIndex(sdThemeIndex);
  ThemeFile draft;
  draft = *original;
  draft.setName(name);
  draft.setAuthor(sdThemeMetadata[1]);
  draft.setInfo(sdThemeMetadata[2]);
  for (int i = 0; i < colorCount; ++i)
    draft.setColor(static_cast<LcdColorIndex>(i), sdThemeColors[i]);

  if (sdThemeDuplicate) {
    const auto path = std::string(THEMES_PATH) + "/" + folder + "/theme.yml";
    if (isFileAvailable(path.c_str(), true)) {
      actionMessage = "THEME FOLDER EXISTS";
      return;
    }
    if (!library->createNewTheme(folder, draft)) {
      actionMessage = "SD SAVE FAILED";
      return;
    }
  } else {
    if (!draft.serialize()) {
      actionMessage = "SD SAVE FAILED";
      return;
    }
    if (sdThemeIndex == library->getThemeIndex()) {
      *original = draft;
      library->setDefaultTheme(sdThemeIndex);
      library->applyTheme(sdThemeIndex);
      importSdTheme();
    }
  }
  openSdThemes();
  const auto found = std::find(sdThemes.begin(), sdThemes.end(), name);
  if (found != sdThemes.end()) {
    selection = scroll = 0;
    v12::ListCursor(selection, scroll, sdThemes.size(), rows).select(found - sdThemes.begin());
  }
  actionMessage = paletteSaveError ? "APPEARANCE SAVE FAILED" : "THEME SAVED";
}

int V12NativeUI::sdThemeTextCapacity() const
{
  constexpr int lengths[] = {SELECTED_THEME_NAME_LEN, ThemeFile::AUTHOR_LENGTH, ThemeFile::INFO_LENGTH};
  return lengths[sdThemeEditRow];
}

const char* V12NativeUI::sdThemeTextLabel() const
{
  return metadataTitles[sdThemeEditRow];
}

void V12NativeUI::activateSdTheme()
{
  actionMessage.clear();
  auto* library = ThemePersistance::instance();
  switch (screen) {
    case Screen::SdThemeList:
      if (!sdThemes.empty()) {
        sdThemeIndex = selection;
        screen = Screen::SdThemeActions;
        selection = scroll = 0;
      }
      break;
    case Screen::SdThemeActions:
      switch (sdThemeActions()[selection]) {
        case SdThemeAction::Activate:
          library->setDefaultTheme(sdThemeIndex);
          library->applyTheme(sdThemeIndex);
          importSdTheme();
          backSdTheme();
          actionMessage = paletteSaveError ? "APPEARANCE SAVE FAILED" : "THEME ACTIVE";
          break;
        case SdThemeAction::Edit: makeSdThemeDraft(false); break;
        case SdThemeAction::Duplicate: makeSdThemeDraft(true); break;
        case SdThemeAction::Delete:
          if (v12::confirm("DELETE THEME", sdThemes[sdThemeIndex].c_str(), true, {})) {
            const bool removed = library->deleteThemeByIndex(sdThemeIndex);
            openSdThemes();
            actionMessage = removed ? "THEME DELETED" : "SD DELETE FAILED";
          }
          break;
      }
      break;
    case Screen::SdThemeEditor:
      sdThemeEditRow = selection;
      sdThemeEditScroll = scroll;
      if (selection < metadataCount) {
        editBuffer = sdThemeMetadata[selection];
        screen = Screen::SdThemeText;
      } else if (selection == saveRow) {
        saveSdTheme();
      } else {
        const int index = selection - metadataCount;
        openColorPicker(ThemePersistance::getColorNames()[index], v12::rgbFrom565(sdThemeColors[index]),
                       [this, index](uint32_t rgb) {
                         sdThemeColors[index] = RGB(GET_RED32(rgb), GET_GREEN32(rgb), GET_BLUE32(rgb));
                       });
      }
      break;
    case Screen::SdThemeText:
      sdThemeMetadata[sdThemeEditRow] = editBuffer;
      backSdTheme();
      break;
    default: break;
  }
}

void V12NativeUI::backSdTheme()
{
  actionMessage.clear();
  switch (screen) {
    case Screen::SdThemeList:
      screen = Screen::Palette;
      selection = appearanceSdThemes;
      scroll = 0;
      break;
    case Screen::SdThemeActions:
      screen = Screen::SdThemeList;
      selection = scroll = 0;
      v12::ListCursor(selection, scroll, sdThemes.size(), rows).select(sdThemeIndex);
      break;
    case Screen::SdThemeEditor:
      screen = Screen::SdThemeActions;
      selection = sdThemeDuplicate ? (sdThemeIndex == 0 ? 1 : 2) : 1;
      scroll = 0;
      break;
    case Screen::SdThemeText:
      screen = Screen::SdThemeEditor;
      selection = sdThemeEditRow;
      scroll = sdThemeEditScroll;
      break;
    default: break;
  }
}

bool V12NativeUI::drawSdThemes(lv_draw_ctx_t* ctx)
{
  if (!onSdThemePage()) return false;
  v12::DesignCanvas ui(ctx, design.active(), v12::theme);
  const auto row = [&](int i, const std::string& label, const std::string& value = {},
                       std::optional<uint16_t> swatch = {}) {
    const int y = top + (i - scroll) * rowHeight;
    ui.selectionRow({8, y, 304, rowHeight - 1}, i == selection);
    ui.text(16, y + 3, value.empty() && !swatch ? 285 : 146, label, ui.ink);
    if (!value.empty())
      ui.text(164, y + 3, swatch ? 106 : 137, value, ui.muted, v12::DesignFont::Small, LV_TEXT_ALIGN_RIGHT);
    if (swatch)
      ui.fill({276, y + 4, 24, 12}, lv_color_make(GET_RED(*swatch), GET_GREEN(*swatch), GET_BLUE(*swatch)));
  };

  const char* command = "ENTER  OPEN";
  if (screen == Screen::SdThemeList) {
    ui.header("SD THEMES");
    const int active = ThemePersistance::instance()->getThemeIndex();
    for (int i = scroll; i < std::min(scroll + rows, int(sdThemes.size())); ++i)
      row(i, sdThemes[i], i == active ? "Active" : "");
  } else if (screen == Screen::SdThemeActions) {
    ui.header("THEME ACTIONS", sdThemes[sdThemeIndex]);
    constexpr const char* labels[] = {"Activate", "Edit", "Duplicate", "Delete"};
    const auto actions = sdThemeActions();
    for (int i = 0; i < int(actions.size()); ++i) row(i, labels[int(actions[i])]);
  } else {
    ui.header(sdThemeDuplicate ? "DUPLICATE THEME" : "EDIT THEME", sdThemeMetadata[0]);
    for (int i = scroll; i < std::min(scroll + rows, saveRow + 1); ++i) {
      if (i < metadataCount) row(i, metadataNames[i], sdThemeMetadata[i]);
      else if (i == saveRow) row(i, "Save to SD");
      else row(i, ThemePersistance::getColorNames()[i - metadataCount], "", sdThemeColors[i - metadataCount]);
    }
    command = selection == saveRow ? "ENTER  SAVE" : "ENTER  EDIT";
  }
  ui.footer(actionMessage.empty() ? "WHEEL  SELECT" : actionMessage, command);
  return true;
}
