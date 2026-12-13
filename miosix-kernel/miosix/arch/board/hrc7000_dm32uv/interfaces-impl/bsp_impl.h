/***************************************************************************
 *   Board-specific inline helpers for the Baofeng DM-32UV (HR_C7000).      *
 *   GPL v2+ with the Miosix linking exception.                            *
 *                                                                          *
 *   ledOn/ledOff drive the green LED (PTB0, active-high, RF 5).            *
 ***************************************************************************/

#pragma once

namespace miosix {

inline void ledOn()
{
    *reinterpret_cast<volatile unsigned int*>(0x14100000u) |= (1u<<0);  //PTB0 high
}

inline void ledOff()
{
    *reinterpret_cast<volatile unsigned int*>(0x14100000u) &= ~(1u<<0); //PTB0 low
}

} //namespace miosix
