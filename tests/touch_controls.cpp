// license:GPLv3+
#include "input/TouchControlState.h"
#include <cassert>
#include <limits>

int main()
{
   using namespace TouchPinball;
   constexpr uint16_t left=1<<6, right=1<<9, staged=1<<7;
   Contacts c;
   assert(c.Add({11, 1, left|staged, .5f, 0, false}));
   assert(c.Add({11, 2, right, .5f, 0, false}));
   assert(c.Mask() == (left|staged|right));
   assert(!c.Add({11, 1, right, .1f, 0, false}));
   c.Remove(11,1);
   assert(c.Mask() == right);
   c.Remove(11,2);
   assert(c.Mask() == 0);

   // Same finger id on a different device and two fingers on one flipper.
   assert(c.Add({11,1,left,.5f,0,false}));
   assert(c.Add({12,1,left,.5f,0,false}));
   c.Remove(11,1);
   assert(c.Mask() == left && c.Find(12,1) != nullptr);
   c.Remove(11,99);
   assert(c.Mask() == left);
   c.Reset();
   assert(c.Mask() == 0 && !c.HasAnalog());

   assert(c.Add({12,1,0,.50f,0,true}));
   assert(c.HasAnalog());
   assert(Pull(.5f,.48f) == 0);
   assert(Pull(.5f,.54f) < Pull(.5f,.61f));
   assert(Pull(.5f,.9f) == 1);
   assert(Pull(.5f,std::numeric_limits<float>::infinity()) == 0);
   c.Remove(12,1);
   assert(!c.HasAnalog());
}
