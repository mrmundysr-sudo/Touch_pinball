// license:GPLv3+
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace TouchPinball
{
struct Contact
{
   uint64_t device, finger;
   uint16_t buttons;
   float originY, pull;
   bool analog;
};

class Contacts
{
public:
   Contact* Find(uint64_t device, uint64_t finger)
   {
      for (auto& c : m_active)
         if (c.device == device && c.finger == finger)
            return &c;
      return nullptr;
   }

   bool Add(Contact c)
   {
      if (Find(c.device, c.finger) || m_active.size() >= 24)
         return false;
      m_active.push_back(c);
      return true;
   }

   void Remove(uint64_t device, uint64_t finger)
   {
      std::erase_if(m_active, [&](const Contact& c) { return c.device == device && c.finger == finger; });
   }

   void Reset() { m_active.clear(); }
   bool HasAnalog() const
   {
      return std::any_of(m_active.begin(), m_active.end(), [](const Contact& c) { return c.analog; });
   }
   uint16_t Mask() const
   {
      uint16_t mask = 0;
      for (const auto& c : m_active) mask |= c.buttons;
      return mask;
   }

private:
   std::vector<Contact> m_active;
};

inline float Pull(float startY, float currentY)
{
   if (!std::isfinite(startY) || !std::isfinite(currentY))
      return 0.f;
   // A short but deliberate pull works even near the lower screen edge.
   return std::clamp((currentY - startY) / .14f, 0.f, 1.f);
}
}
