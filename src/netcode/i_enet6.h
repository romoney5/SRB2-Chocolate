// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 2024 by Sonic Team Junior.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  i_enet6.h
/// \brief ENet6 driver, peers.

#ifndef __I_ENET6__
#define __I_ENET6__

/**	\brief	The I_InitENet6Network function

	\return	true if going or in a netgame, else it's false
*/
boolean I_InitENet6Network(void);

/**	\brief	The I_InitENet6Network function

	\return	true if ENet6 stack was initilized, else it's false
*/
boolean I_InitENet6Driver(void);
void I_ShutdownENet6Driver(void);

#endif
