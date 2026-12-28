#ifndef PRIVILEGES_HPP
# define PRIVILEGES_HPP

# include <string>
# include <sys/types.h>

struct UserIdentity
{
	std::string	name;
	std::string	home;
	uid_t		uid;
	gid_t		gid;
};

UserIdentity	lookupUser(const std::string &name);
void			checkUserSwitch(const UserIdentity &user);
void			switchUser(const UserIdentity &user);

#endif
