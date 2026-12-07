// license:GPLv3+
// Included by InputManager.cpp after the input actions and settings types are available.
namespace
{
constexpr size_t Coin = 0, Menu = 1, LeftFlip = 6, StagedLeft = 7, CenterNudge = 8,
   RightFlip = 9, StagedRight = 10, Start = 11;
constexpr size_t Launch = 12;
constexpr const char* TouchLabels[] = { "Coin", "Menu", "Left Magna", "Right Magna", "Nudge left", "Nudge right",
   "Left flipper", "Staged left", "Nudge center", "Right flipper", "Staged right", "Start", "Launch" };

std::array<RECT, 13> ThumbLayout()
{
   return {{ {0,0,40,12}, {60,0,100,12}, {0,12,35,31}, {65,12,100,31}, {0,31,38,47},
      {62,31,100,47}, {0,47,50,87}, {0,47,50,87}, {38,31,62,47}, {50,47,100,87},
      {50,47,100,87}, {0,87,45,100}, {57,87,100,100} }};
}

bool ValidRect(const RECT& r)
{
   return r.left >= 0 && r.top >= 0 && r.right <= 100 && r.bottom <= 100
      && r.right - r.left >= 5 && r.bottom - r.top >= 5;
}

auto TouchConfigPath()
{
   return g_app->m_fileLocator.GetAppPath(FileLocator::AppSubFolder::Preferences) / "TouchPinballControls-v1.txt";
}
}

void InputManager::LoadTouchControls()
{
   m_touchCustom = ThumbLayout();
#ifndef __ANDROID__
   m_touchPreset = 0;
   m_phoneHaptic = 1.f;
   m_touchSmartAudio = false;
   return;
#endif
   std::ifstream in(TouchConfigPath());
   int version = 0, preset = 0;
   bool motion = false, smart = false;
   float haptic = 0.f, music = 0.f, effects = 0.f;
   auto boxes = m_touchCustom;
   if (!(in >> version >> preset >> motion >> haptic >> smart >> music >> effects) || version != 1
       || preset < 0 || preset > 2 || !std::isfinite(haptic) || !std::isfinite(music) || !std::isfinite(effects))
      return;
   for (auto& r : boxes)
      if (!(in >> r.left >> r.top >> r.right >> r.bottom) || !ValidRect(r))
         return;
   m_touchCustom = boxes;
   m_touchPreset = preset;
   m_touchMotion = motion;
   m_touchSmartAudio = smart;
   m_phoneHaptic = std::clamp(haptic, 0.f, 1.f);
   m_touchMusic = std::clamp(music, 0.f, 1.f);
   m_touchEffects = std::clamp(effects, 0.f, 1.f);
}

bool InputManager::SaveTouchControls() const
{
   const auto path = TouchConfigPath();
   auto tmp = path; tmp += ".tmp";
   std::ofstream out(tmp, std::ios::trunc);
   out << 1 << ' ' << m_touchPreset << ' ' << m_touchMotion << ' ' << m_phoneHaptic << ' '
       << m_touchSmartAudio << ' ' << m_touchMusic << ' ' << m_touchEffects << '\n';
   for (const auto& r : m_touchCustom)
      out << r.left << ' ' << r.top << ' ' << r.right << ' ' << r.bottom << '\n';
   out.close();
   if (!out) return false;
   std::error_code err;
   std::filesystem::rename(tmp, path, err);
   return !err;
}

void InputManager::CancelTouchControls()
{
   m_touchContacts.Reset();
   if (m_touchTapLaunchSlot >= 0)
      m_inputActions[GetLaunchBallActionId()]->SetDirectState(m_touchTapLaunchSlot, false);
   m_touchTapLaunchUntil = 0;
   for (const auto& region : m_touchRegionMap)
      m_inputActions[region.actionId]->SetDirectState(region.directStateSlot, false);
   if (m_plungerHandler)
      m_plungerHandler->CancelTouchPull();
   m_touchGravityReady = false;
}

void InputManager::ApplyTouchLayout()
{
   CancelTouchControls();
   const auto boxes = m_touchPreset == 0 ? m_touchClassic : m_touchPreset == 2 ? m_touchCustom : ThumbLayout();
   for (size_t i=0; i<boxes.size(); ++i)
      m_touchRegionMap[i].region = boxes[i];
}

void InputManager::PushTouchEvent(const SDL_TouchFingerEvent& finger)
{
   // Look up identity before examining position. The end event may be outside its original zone.
   const bool up = finger.type == SDL_EVENT_FINGER_UP, canceled = finger.type == SDL_EVENT_FINGER_CANCELED;
   auto* active = m_touchContacts.Find(finger.touchID, finger.fingerID);
   const bool rotated = fmodf(m_player->m_ptable->GetViewSetup().mViewportRotation, 360.f) != 0.f;
   const float dragY = rotated ? finger.x : finger.y;
   if (up || canceled)
   {
      if (!active) return;
      if (active->analog)
      {
         const float pull = TouchPinball::Pull(active->originY, dragY);
         if (canceled || m_touchEditing || m_player->m_liveUI->IsOpened())
            m_plungerHandler->CancelTouchPull();
         else if (pull > .07f)
            m_plungerHandler->ReleaseTouchPull(pull);
         else
         {
            m_plungerHandler->CancelTouchPull();
            // Button-style fallback also works when a mechanical table listens for its Launch key.
            m_inputActions[GetLaunchBallActionId()]->SetDirectState(m_touchTapLaunchSlot, true);
            m_touchTapLaunchUntil = SDL_GetTicks() + 100;
         }
      }
      m_touchContacts.Remove(finger.touchID, finger.fingerID);
   }
   else if (finger.type == SDL_EVENT_FINGER_MOTION)
   {
      if (active && active->analog && !m_touchEditing)
      {
         active->pull = TouchPinball::Pull(active->originY, dragY);
         m_plungerHandler->UpdateTouchPull(active->pull);
      }
      return;
   }
   else
   {
      if (active || m_player->m_overall_frames < 5 || m_player->IsVR() || m_touchEditing ||
          !std::isfinite(finger.x) || !std::isfinite(finger.y) || m_player->m_liveUI->IsOpened())
         return;
      const int w = m_player->m_playfieldWnd->GetWidth(), h = m_player->m_playfieldWnd->GetHeight();
      const POINT point{ static_cast<int>(w * finger.x), static_cast<int>(h * finger.y) };
      // Keep button zones deterministic at shared edges and never fire both flippers with one contact.
      constexpr size_t order[] = { Menu, Start, Launch, Coin, LeftFlip, RightFlip, 2, 3, 4, 5, CenterNudge };
      size_t hit = m_touchRegionMap.size();
      for (size_t i : order)
         if (Intersect(m_touchRegionMap[i].region, w, h, point, rotated)) { hit = i; break; }
      if (hit == m_touchRegionMap.size()) return;
      if (hit == Menu) CancelTouchControls(); // send held flipper key-ups before menu suppresses table input
      uint16_t mask = static_cast<uint16_t>(1u << hit);
      if (hit == LeftFlip) mask |= (1u << StagedLeft);
      if (hit == RightFlip) mask |= (1u << StagedRight);
      const Plunger* analog = nullptr;
      if (hit == Launch && !m_touchContacts.HasAnalog() && !m_plungerHandler->HasPlungerSensor())
      {
         for (const auto* part : m_player->m_ptable->GetParts())
            if (part->GetItemType() == eItemPlunger)
            {
               const auto* p = static_cast<const Plunger*>(part);
               if (p->m_d.m_mechPlunger && !p->m_d.m_autoPlunger)
               {
                  if (analog) { analog = nullptr; break; } // ambiguous table: use ordinary launch key
                  analog = p;
               }
            }
      }
      if (!m_touchContacts.Add({finger.touchID, finger.fingerID, analog ? uint16_t(0) : mask, dragY, 0.f, analog != nullptr}))
         return;
      if (analog) m_plungerHandler->SetTouchPull(analog, 0.f);
   }
   const uint16_t held = m_touchContacts.Mask();
   for (size_t i=0; i<m_touchRegionMap.size(); ++i)
   {
      const auto& r = m_touchRegionMap[i];
      m_inputActions[r.actionId]->SetDirectState(r.directStateSlot, (held & (1u << i)) != 0);
   }
}

void InputManager::UpdateTouchMotion()
{
#ifdef __ANDROID__
   if (!m_touchMotion || !m_player->m_liveUI || !m_player->IsPlaying() || m_touchEditing || m_player->m_liveUI->IsOpened())
   {
      m_touchGravityReady = false;
      return;
   }
   if (!m_touchSensorTried)
   {
      m_touchSensorTried = true;
      m_touchSensorInitialized = SDL_InitSubSystem(SDL_INIT_SENSOR);
      int count = 0;
      SDL_SensorID* ids = m_touchSensorInitialized ? SDL_GetSensors(&count) : nullptr;
      for (int i = 0; ids && i < count; ++i)
         if (SDL_GetSensorTypeForID(ids[i]) == SDL_SENSOR_ACCEL)
            if ((m_touchAccelerometer = SDL_OpenSensor(ids[i]))) break;
      SDL_free(ids);
   }
   const uint64_t now = SDL_GetTicks();
   if (!m_touchAccelerometer || now - m_touchMotionMs < 20) return;
   m_touchMotionMs = now;
   float data[3];
   if (!SDL_GetSensorData(m_touchAccelerometer, data, 3)) return;
   if (!m_touchGravityReady)
   {
      std::copy_n(data, 3, m_touchGravity);
      m_touchGravityReady = true;
      return;
   }
   const float dx = data[0] - m_touchGravity[0], dy = data[1] - m_touchGravity[1];
   for (int i=0; i<3; ++i) m_touchGravity[i] = .93f * m_touchGravity[i] + .07f * data[i];
   const float impulse = std::hypot(dx, dy);
   if (impulse < 3.4f || now < m_touchLastNudgeMs + 355) return;
   m_touchLastNudgeMs = now;
   const bool rotated = fmodf(m_player->m_ptable->GetViewSetup().mViewportRotation, 360.f) != 0.f;
   const float direction = (rotated ? dy : dx) < 0.f ? 285.f : 75.f;
   m_nudgeHandler->ApplyKeyboardImpulse(direction, m_nudgeHandler->GetKeyboardNudgeStrength() * std::clamp(impulse / 12.f, .25f, .65f));
#endif
}

void InputManager::ApplyTouchAudio()
{
#ifdef __ANDROID__
   if (m_touchSmartAudio)
   {
      m_player->m_backglassVolume = m_touchMusic;
      m_player->m_playfieldVolume = m_touchEffects;
   }
   else
   {
      m_player->m_backglassVolume = dequantizeUnsignedPercent(m_player->m_ptable->m_settings.GetPlayer_MusicVolume());
      m_player->m_playfieldVolume = dequantizeUnsignedPercent(m_player->m_ptable->m_settings.GetPlayer_SoundVolume());
   }
#endif
}

void InputManager::CloseTouchEditor()
{
   m_touchEditing = false;
   CancelTouchControls();
}

void InputManager::TouchControlEditor()
{
#ifdef __ANDROID__
   if (!m_player->m_liveUI->IsInGameUIOpened())
   {
      if (m_touchEditing) CloseTouchEditor();
      return;
   }
   const ImVec2 viewport = ImGui::GetIO().DisplaySize;
   ImGui::SetNextWindowPos(ImVec2(viewport.x - 12.f, viewport.y - 12.f), ImGuiCond_Always, ImVec2(1.f, 1.f));
   ImGui::Begin("##TouchControlShortcut", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
   if (!m_touchEditing && ImGui::Button("Touch Controls"))
   {
      CancelTouchControls();
      m_touchEditing = true;
   }
   ImGui::End();
   if (!m_touchEditing) return;

   ImGui::SetNextWindowPos(ImVec2(viewport.x * .5f, viewport.y * .5f), ImGuiCond_Always, ImVec2(.5f, .5f));
   ImGui::SetNextWindowSize(ImVec2(std::min(620.f, viewport.x - 24.f), viewport.y * .85f), ImGuiCond_Always);
   ImGui::Begin("Touch Controls Editor", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
   ImGui::TextWrapped("Choose a preset or customise the boxes below. Flipper zones are hidden during play.");
   const char* presets[] = { "Classic", "Thumb Friendly", "Custom" };
   if (ImGui::Combo("Preset", &m_touchPreset, presets, IM_ARRAYSIZE(presets))) ApplyTouchLayout();
   if (m_touchPreset == 2)
   {
      if (ImGui::BeginCombo("Zone", TouchLabels[m_touchEditRegion]))
      {
         for (int i=0; i<13; ++i)
            if (i != StagedLeft && i != StagedRight && ImGui::Selectable(TouchLabels[i], i == m_touchEditRegion))
               m_touchEditRegion = i;
         ImGui::EndCombo();
      }
      auto& r = m_touchCustom[m_touchEditRegion];
      int w = r.right - r.left, h = r.bottom - r.top, x = r.left, y = r.top;
      bool change = ImGui::SliderInt("Horizontal position", &x, 0, 100-w);
      change |= ImGui::SliderInt("Vertical position", &y, 0, 100-h);
      change |= ImGui::SliderInt("Width", &w, 5, 100-x);
      change |= ImGui::SliderInt("Height", &h, 5, 100-y);
      if (change)
      {
         r = RECT{x,y,x+w,y+h};
         if (m_touchEditRegion == LeftFlip) m_touchCustom[StagedLeft] = r;
         if (m_touchEditRegion == RightFlip) m_touchCustom[StagedRight] = r;
         ApplyTouchLayout();
      }
      if (ImGui::Button("Reset custom to Thumb Friendly")) { m_touchCustom = ThumbLayout(); ApplyTouchLayout(); }
   }
   const auto top = ImGui::GetCursorScreenPos();
   const auto canvas = ImVec2(std::max(120.f, ImGui::GetContentRegionAvail().x), 185.f);
   ImGui::InvisibleButton("##LayoutPreview", canvas);
   if (m_touchPreset == 2 && ImGui::IsItemActivated())
   {
      const auto pos = ImGui::GetIO().MousePos;
      const float x = (pos.x-top.x)*100.f/canvas.x, y = (pos.y-top.y)*100.f/canvas.y;
      m_touchDragZone = -1;
      constexpr int priority[] = { 1,11,12,0,6,9,2,3,4,5,8 };
      for (int i : priority)
      {
         const auto& r = m_touchCustom[i];
         if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
         {
            m_touchDragZone = m_touchEditRegion = i;
            m_touchDragStart = r;
            break;
         }
      }
   }
   if (m_touchPreset == 2 && m_touchDragZone >= 0 && ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
   {
      const auto d = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
      const auto begin = m_touchDragStart;
      const auto dx = std::clamp(static_cast<int>(std::lround(d.x*100.f/canvas.x)), -static_cast<int>(begin.left), 100-static_cast<int>(begin.right));
      const auto dy = std::clamp(static_cast<int>(std::lround(d.y*100.f/canvas.y)), -static_cast<int>(begin.top), 100-static_cast<int>(begin.bottom));
      auto& r = m_touchCustom[m_touchDragZone];
      if (r.left != begin.left+dx || r.top != begin.top+dy)
      {
         r = RECT{begin.left+dx, begin.top+dy, begin.right+dx, begin.bottom+dy};
         if (m_touchDragZone == LeftFlip) m_touchCustom[StagedLeft] = r;
         if (m_touchDragZone == RightFlip) m_touchCustom[StagedRight] = r;
         ApplyTouchLayout();
      }
   }
   auto* draw = ImGui::GetWindowDrawList();
   const auto vec = [&](float x, float y) { return ImVec2(top.x + x * canvas.x / 100.f, top.y + y * canvas.y / 100.f); };
   draw->AddRectFilled(top, vec(100,100), IM_COL32(25,25,33,255));
   for (int i=0; i<13; ++i)
   {
      if (i == StagedLeft || i == StagedRight) continue;
      const auto& r = m_touchRegionMap[i].region;
      const auto a = vec(static_cast<float>(r.left), static_cast<float>(r.top));
      const auto b = vec(static_cast<float>(r.right), static_cast<float>(r.bottom));
      if (m_touchPreset == 2 && i == m_touchEditRegion) draw->AddRectFilled(a,b,IM_COL32(97,140,220,70));
      draw->AddRect(a,b,IM_COL32(130,165,225,220));
      if ((b.x-a.x) > 42.f && (b.y-a.y) > 13.f) draw->AddText(ImVec2(a.x + 3.f,a.y + 2.f), IM_COL32_WHITE, TouchLabels[i]);
   }
   ImGui::Checkbox("Motion nudging (optional)", &m_touchMotion);
   if (m_touchMotion && m_touchSensorTried && !m_touchAccelerometer) ImGui::TextUnformatted("Accelerometer unavailable.");
   ImGui::SliderFloat("Phone haptic strength", &m_phoneHaptic, 0.f, 1.f, "%.2f");
   ImGui::SeparatorText("Touch Smart Audio");
   bool audioChanged = ImGui::Checkbox("Mix for personal music", &m_touchSmartAudio);
   if (m_touchSmartAudio)
   {
      audioChanged |= ImGui::SliderFloat("Table music / backglass", &m_touchMusic, 0.f, 1.f, "%.2f");
      audioChanged |= ImGui::SliderFloat("Playfield effects", &m_touchEffects, 0.f, 1.f, "%.2f");
      ImGui::TextWrapped("Start your music in another app. Pinball does not pause it or change its volume.");
   }
   if (audioChanged) { ApplyTouchAudio(); m_player->UpdateVolume(); }

   if (ImGui::Button("Save and close"))
   {
      if (SaveTouchControls()) CloseTouchEditor();
      else ImGui::OpenPopup("Could not save touch preferences");
   }
   if (ImGui::BeginPopupModal("Could not save touch preferences", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      ImGui::TextUnformatted("Preferences weren’t written. Please try again.");
      if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
   }
   ImGui::End();
#endif
}
