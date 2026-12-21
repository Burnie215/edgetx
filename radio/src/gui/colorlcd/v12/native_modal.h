/* HelloRadio V12 modal alerts. GPLv2 or later. */
#pragma once

#include <functional>
#include <string>
#include "keys.h"
#include "popups.h"

namespace v12 {

using ModalCheck = std::function<bool(std::string&)>;

void showAlert(const char* title, std::string message, const char* action,
               const ModalCheck& check = {}, bool dismissible = true);
bool confirm(const char* title, const char* message, bool checkPower,
             const std::function<bool()>& autoConfirm);
#if defined(EXTERNAL_ANTENNA)
bool chooseExternalAntenna();
#endif
void showDocument(const std::string& path, const char* title, bool checklist);
void runProgress(const std::function<void(const ProgressHandler&)>& operation);

bool modalKey(event_t event);
bool modalRotate(int steps);

}  // namespace v12
