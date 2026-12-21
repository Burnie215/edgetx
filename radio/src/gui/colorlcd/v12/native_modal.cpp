/* HelloRadio V12 modal alerts. GPLv2 or later. */
#include "native_modal.h"

#include <algorithm>
#include <cstring>

#include "edgetx.h"
#include "mainwindow.h"
#include "native_ui.h"
#include "sdcard.h"
#include "ui_components.h"

namespace v12 {
namespace {

class ModalSurface;
ModalSurface* activeModal = nullptr;

class ModalSurface {
 public:
  ModalSurface() : previous(activeModal)
  {
    cancelSplash();
    obj = lv_obj_create(MainWindow::instance()->getLvObj());
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LCD_W, LCD_H);
    lv_obj_set_style_bg_color(obj, theme.background(), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, [](lv_event_t* event) {
      auto* modal = static_cast<ModalSurface*>(lv_event_get_user_data(event));
      modal->draw(lv_event_get_draw_ctx(event));
    }, LV_EVENT_DRAW_MAIN, this);
    activeModal = this;
  }

  virtual ~ModalSurface()
  {
    activeModal = previous;
    lv_obj_del(obj);
  }

  virtual void key(event_t event) = 0;
  virtual void rotate(int steps) = 0;

 protected:
  void redraw() { lv_obj_invalidate(obj); }
  Painter painter(lv_draw_ctx_t* ctx) const
  {
    return Painter(ctx, design);
  }
  Design layout() const { return design; }

 private:
  virtual void draw(lv_draw_ctx_t* ctx) const = 0;
  ModalSurface* previous;
  lv_obj_t* obj;
  Design design = V12NativeUI::surfaceDesign();
};

class Modal final : public ModalSurface {
 public:
  Modal(const char* title, std::string message, const char* action,
        bool confirmation, bool dismissible,
        const char* leftLabel = STR_CANCEL, const char* rightLabel = STR_OK)
      : title(title), message(std::move(message)), action(action),
        confirmation(confirmation), dismissible(dismissible),
        leftLabel(leftLabel), rightLabel(rightLabel) {}

  void key(event_t event) override
  {
    if (!dismissible || (event & _MSK_KEY_FLAGS) != _MSK_KEY_BREAK) return;
    if (!confirmation) {
      closed = true;
    } else if (event == EVT_KEY_BREAK(KEY_ENTER) || event == EVT_KEY_BREAK(KEY_EXIT)) {
      confirmed = selected && event == EVT_KEY_BREAK(KEY_ENTER);
      closed = true;
    } else if (event == EVT_KEY_BREAK(KEY_PAGEUP) || event == EVT_KEY_BREAK(KEY_PAGEDN)) {
      selected = event == EVT_KEY_BREAK(KEY_PAGEDN);
      redraw();
    }
  }

  void rotate(int steps) override
  {
    if (!confirmation || !steps) return;
    selected = wrapListIndex(int(selected) + steps, 2);
    redraw();
  }

  bool wait(bool checkPower, const ModalCheck& check)
  {
    MainWindow::instance()->blockUntilClose(checkPower, [&] {
      if (closed) return true;
      if (!check) return false;
      auto updated = message;
      if (check(updated)) return true;
      if (updated != message) {
        message = std::move(updated);
        redraw();
      }
      return false;
    });
    return confirmed;
  }

 private:
  void draw(lv_draw_ctx_t* ctx) const override
  {
    auto ui = painter(ctx);
    ui.title(confirmation && title ? title : STR_WARNING, nullptr);
    if (confirmation) {
      lv_point_t textSize;
      lv_txt_get_size(&textSize, message.c_str(), getFont(FONT(STD)), 0, 0, 272, LV_TEXT_FLAG_NONE);
      const int messageHeight = std::clamp<int>(textSize.y, 23, 108);
      const int top = (240 - messageHeight - 49) / 2;
      const int buttonY = top + messageHeight + 20;
      ui.panel(12, top, 296, messageHeight + 17, true);
      ui.label(23, top + 8, 272, messageHeight, message.c_str(), theme.text());
      ui.row(buttonY, !selected, 12, 145);
      ui.row(buttonY, selected, 163, 145);
      ui.label(16, buttonY + 2, 135, 16, leftLabel, theme.text(), FONT(XS), LV_TEXT_ALIGN_CENTER);
      ui.label(167, buttonY + 2, 135, 16, rightLabel, theme.text(), FONT(XS), LV_TEXT_ALIGN_CENTER);
      ui.footer("EXIT", "ENTER");
    } else {
      ui.panel(12, 45, 296, 135, true);
      ui.label(23, 55, 282, 35, title ? title : "", theme.warm(), FONT(L));
      ui.label(23, 93, 272, 76, message.c_str(), theme.text(), FONT(XS));
      if (dismissible) ui.footer(action ? action : STR_OK, "");
    }
  }

  const char* title;
  std::string message;
  const char* action;
  bool confirmation;
  bool dismissible;
  const char* leftLabel;
  const char* rightLabel;
  bool selected = false;
  bool closed = false;
  bool confirmed = false;
};

class Document final : public ModalSurface {
 public:
  Document(const char* title, bool checklist, std::string contents)
      : title(title), checklist(checklist)
  {
    size_t start = 0;
    while (start < contents.size()) {
      const auto end = contents.find_first_of("\r\n", start);
      auto line = contents.substr(start, end - start);
      addLine(line);
      if (end == std::string::npos) break;
      start = end + 1;
      if (contents[end] == '\r' && start < contents.size() && contents[start] == '\n') ++start;
    }
    if (rows.empty()) rows.push_back({"Empty file"});
  }

  void wait()
  {
    MainWindow::instance()->blockUntilClose(true, [&] { return closed; });
  }

  void key(event_t event) override
  {
    if (event == EVT_KEY_BREAK(KEY_EXIT)) {
      closed = checked == steps;
    } else if (event == EVT_KEY_BREAK(KEY_ENTER)) {
      if (selection == static_cast<int>(rows.size())) {
        closed = checked == steps;
      } else {
        const auto step = rows[selection].step;
        if (step >= 0 && step <= checked) {
          checked = step == checked ? step + 1 : step;
          const auto next = std::find_if(rows.begin(), rows.end(), [&](const Row& row) {
            return row.step == checked;
          });
          listCursor().select(static_cast<int>(next - rows.begin()));
        }
      }
    }
    redraw();
  }

  void rotate(int amount) override
  {
    listCursor().move(amount);
    redraw();
  }

 private:
  struct Row {
    std::string text;
    int step = -1;
    bool indented = false;
  };

  ListCursor listCursor()
  {
    return ListCursor(selection, scroll, rows.size() + 1, ListMetrics::plainRows(layout()));
  }

  void addLine(std::string line)
  {
    const bool item = checklist && !line.empty() && line.front() == '=';
    int step = item ? steps++ : -1;
    if (item) line.erase(0, 1);
    std::replace(line.begin(), line.end(), '\t', ' ');
    for (size_t i = 0; i + 2 < line.size(); ++i) {
      if (line.compare(i, 3, "\\up") == 0) line.replace(i, 3, CHAR_UP);
      else if (line.compare(i, 3, "\\dn") == 0) line.replace(i, 3, CHAR_DOWN);
    }
    size_t offset = 0;
    do {
      const size_t count = _lv_txt_get_next_line(line.c_str() + offset,
          getFont(FONT(XXS)), 0, item ? 245 : 282, nullptr, LV_TEXT_FLAG_NONE);
      if (!count) {
        rows.push_back({line.substr(offset), step, item});
        break;
      }
      rows.push_back({line.substr(offset, count), step, item});
      step = -1;
      offset += count;
    } while (offset < line.size());
  }

  void draw(lv_draw_ctx_t* ctx) const override
  {
    auto ui = painter(ctx);
    ui.title(title, checklist ? STR_PREFLIGHT : "");
    for (int i = 0; i < ListMetrics::plainRows(layout()); ++i) {
      const int index = scroll + i;
      const int y = ui.plainListY(i);
      if (index == static_cast<int>(rows.size())) {
        ui.actionRow(y, selection == index, STR_EXIT, nullptr, checked == steps);
        break;
      }
      const auto& row = rows[index];
      if (row.step >= 0) {
        ui.checkRow(y, selection == index, "", row.step < checked);
      } else if (selection == index) {
        ui.row(y, true);
      }
      const int x = row.indented ? 25 : 15;
      ui.label(x, y + 3, row.indented ? 245 : 282, 16, row.text.c_str(),
               row.step > checked ? theme.muted() : theme.text(), FONT(XXS));
    }
    ui.footer(checked == steps ? "EXIT  CLOSE" : "WHEEL  SCROLL",
              checked == steps ? "" : "ENTER  CHECK",
              layout() == Design::Fusion ? visibleListRange(rows.size() + 1, scroll, ListMetrics::plainVisible) :
                                           std::string{});
  }

  const char* title;
  bool checklist;
  bool closed = false;
  int selection = 0;
  int scroll = 0;
  int steps = 0;
  int checked = 0;
  std::vector<Row> rows;
};

class ProgressSurface final : public ModalSurface {
 public:
  void key(event_t) override {}
  void rotate(int) override {}

  void update(const char* item, const char* status, int count, int total)
  {
    name = item ? item : "";
    message = status ? status : "";
    percent = total > 0 ? std::clamp<int>(int64_t(count) * 100 / total, 0, 100) : 0;
    redraw();
    lv_refr_now(nullptr);
  }

 private:
  void draw(lv_draw_ctx_t* ctx) const override
  {
    auto ui = painter(ctx);
    ui.title(STR_FLASH_DEVICE, name.c_str());
    ui.panel(13, 69, 294, 108);
    ui.label(23, 86, 274, 33, message.c_str(), theme.text(), FONT(XS));
    ui.progressTrack(23, 139, 274, percent);
    const auto value = std::to_string(percent) + "%";
    ui.label(23, 151, 274, 15, value.c_str(), theme.muted(), FONT(XXS));
  }

  std::string name;
  std::string message;
  int percent = 0;
};

}  // namespace

void showAlert(const char* title, std::string message, const char* action,
               const ModalCheck& check, bool dismissible)
{
  Modal modal(title, std::move(message), action, false, dismissible);
  modal.wait(true, check);
}

bool confirm(const char* title, const char* message, bool checkPower,
             const std::function<bool()>& autoConfirm)
{
  Modal modal(title, message ? message : "", nullptr, true, true);
  bool automatic = false;
  const bool accepted = modal.wait(checkPower, [&](std::string&) {
    automatic = autoConfirm && autoConfirm();
    return automatic;
  });
  return accepted || automatic;
}

#if defined(EXTERNAL_ANTENNA)
bool chooseExternalAntenna()
{
  Modal modal(STR_ANTENNA, STR_ANTENNACONFIRM2, nullptr, true, true,
              STR_USE_INTERNAL_ANTENNA, STR_USE_EXTERNAL_ANTENNA);
  return modal.wait(true, {});
}
#endif

void showDocument(const std::string& path, const char* title, bool checklist)
{
  FIL file;
  if (f_open(&file, path.c_str(), FA_READ) != FR_OK) {
    showAlert(title, STR_SDCARD_ERROR, STR_OK);
    return;
  }
  constexpr UINT capacity = 64 * 1024;
  std::string contents(std::min<UINT>(f_size(&file), capacity), '\0');
  UINT length = 0;
  const auto status = f_read(&file, contents.data(), contents.size(), &length);
  f_close(&file);
  if (status != FR_OK) {
    showAlert(title, STR_SDCARD_ERROR, STR_OK);
    return;
  }
  contents.resize(length);
  Document document(title, checklist, std::move(contents));
  document.wait();
}

void runProgress(const std::function<void(const ProgressHandler&)>& operation)
{
  ProgressSurface surface;
  operation([&](const char* item, const char* status, int count, int total) {
    surface.update(item, status, count, total);
  });
}

bool modalKey(event_t event)
{
  if (!activeModal) return false;
  activeModal->key(event);
  return true;
}

bool modalRotate(int steps)
{
  if (!activeModal) return false;
  activeModal->rotate(steps);
  return true;
}

}  // namespace v12
