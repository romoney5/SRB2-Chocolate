// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 1993-1996 by id Software, Inc.
// Copyright (C) 1998-2000 by DooM Legacy Team.
// Copyright (C) 1999-2024 by Sonic Team Junior.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  m_iplist.cpp
/// \brief joined ip list saving/loading

#include <string>
#include <vector>
#include <fstream>
#include <sstream>

extern "C"
{
#include "m_iplist.h"
#include "doomtype.h"
#include "console.h"
#include <cstdio>
#include "d_main.h"
}

struct ip_listing_t
{
	std::string server_name;
	std::string address;
	std::string join_date;
};


char joinedIP[MAX_LOGIP];

static std::vector<ip_listing_t> ip_list = {};

// This adds an entry to the above array
void M_AddToJoinedIPs(char *address, char *date, char *servname)
{
	if (stricmp(address, "self") == 0)
		return;

	if ((INT32)ip_list.size() > NUMLOGIP)
	{
		ip_list.erase(ip_list.end());
	}

	// remove any duplicates
	for (size_t i = 0; i < ip_list.size(); i++)
	{
		if (ip_list[i].address == address)
		{
			ip_list.erase(std::next(ip_list.begin(), i));

			i--;
		}
	}

	// Start by moving every IP up 1 slot (dropping the last IP in the table)
	// and add the new IP at the start of the table!
	ip_list.emplace(ip_list.begin(), ip_listing_t {
		.server_name = servname,
		.address = address,
		.join_date = date,
	});

	CONS_Printf("Added %s (%s) to joined server list\n", servname, address);

	M_SaveJoinedIPs();
}

boolean M_RemoveJoinedIP(UINT32 index)
{
	ip_list.erase(std::next(ip_list.begin(), index));

	M_SaveJoinedIPs();

	return true;
}

const char *M_GetSavedIP_Name(UINT32 index)
{
	return ip_list[index].server_name.c_str();
}

const char *M_GetSavedIP_Date(UINT32 index)
{
	return ip_list[index].join_date.c_str();
}

const char *M_GetSavedIP_Address(UINT32 index)
{
	return ip_list[index].address.c_str();
}

UINT32 M_GetSavedIPs_TotalLength(void)
{
	return ip_list.size();
}


void M_SaveJoinedIPs(void)
{
	const char *filepath = va("%s" PATHSEP "%s", srb2home, IPLOGFILE);
	FILE *file = fopen(filepath, "w");

	if (!file)
	{
		CONS_Alert(CONS_WARNING, "Could not open IP list file " IPLOGFILE "\n");

		return;
	}

	for (ip_listing_t ip_listing : ip_list)
	{
		fprintf(file, "%s" IPLOGFILESEP "%s" IPLOGFILESEP "%s\n", ip_listing.address.c_str(), ip_listing.join_date.c_str(), ip_listing.server_name.c_str());
	}

	fclose(file);
}

// romoney5: inspired by https://stackoverflow.com/questions/3910326/c-read-file-line-by-line-then-split-each-line-using-the-delimiter
void M_LoadJoinedIPs(void)
{
	char *filepath = va("%s" PATHSEP IPLOGFILE, srb2home);
	
	std::ifstream file(filepath);
	std::string line;

	ip_list.clear();

	while (std::getline(file, line))
	{
		std::stringstream stream(line);

		std::string address, join_date, server_name;

		std::getline(stream, address, IPLOGFILESEP_CHAR);
		std::getline(stream, join_date, IPLOGFILESEP_CHAR);
		std::getline(stream, server_name, IPLOGFILESEP_CHAR);

		ip_list.push_back(ip_listing_t {
			.server_name = server_name,
			.address = address,
			.join_date = join_date,
		});
	}

	file.close();
}
