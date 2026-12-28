#include "Privileges.hpp"

#include <cstdlib>
#include <grp.h>
#include <pwd.h>
#include <stdexcept>
#include <unistd.h>

UserIdentity	lookupUser(const std::string &name)
{
	struct passwd	*entry;
	UserIdentity	user;

	entry = getpwnam(name.c_str());
	if (!entry)
		throw std::runtime_error("unknown user: " + name);
	user.name = entry->pw_name;
	user.home = entry->pw_dir;
	user.uid = entry->pw_uid;
	user.gid = entry->pw_gid;
	return (user);
}

void	checkUserSwitch(const UserIdentity &user)
{
	if (geteuid() != 0 && geteuid() != user.uid)
		throw std::runtime_error("cannot switch to user " + user.name + ": root privileges required");
}

static void	applyUserEnvironment(const UserIdentity &user)
{
	setenv("HOME", user.home.c_str(), 1);
	setenv("USER", user.name.c_str(), 1);
	setenv("LOGNAME", user.name.c_str(), 1);
}

void	switchUser(const UserIdentity &user)
{
	checkUserSwitch(user);
	if (geteuid() == 0)
	{
		if (initgroups(user.name.c_str(), user.gid) < 0)
			throw std::runtime_error("initgroups failed for " + user.name);
		if (setgid(user.gid) < 0)
			throw std::runtime_error("setgid failed for " + user.name);
		if (setuid(user.uid) < 0)
			throw std::runtime_error("setuid failed for " + user.name);
		if (user.uid != 0 && setuid(0) == 0)
			throw std::runtime_error("privileges were not dropped for " + user.name);
	}
	if (getuid() != user.uid || geteuid() != user.uid)
		throw std::runtime_error("unexpected uid after switching to " + user.name);
	applyUserEnvironment(user);
}
