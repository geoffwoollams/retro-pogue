// In place of MesenCE's: names only, and no folders behind them
#include "pch.h"
#include "Utilities/FolderUtilities.h"

string FolderUtilities::GetHomeFolder() { return ""; }
string FolderUtilities::GetSaveFolder() { return ""; }
string FolderUtilities::GetFirmwareFolder() { return ""; }
void FolderUtilities::CreateFolder(string folder) {}
vector<string> FolderUtilities::GetFilesInFolder(string rootFolder, std::unordered_set<string> extensions, bool recursive, int maxDepth) { return {}; }

string FolderUtilities::GetFilename(string filepath, bool includeExtension)
{
	string name = filepath.substr(filepath.find_last_of('/') + 1);
	return includeExtension ? name : name.substr(0, name.find_last_of('.'));
}

string FolderUtilities::GetExtension(string filename)
{
	size_t dot = filename.find_last_of('.');
	string extension = dot == string::npos ? "" : filename.substr(dot);
	for(char& c : extension) {
		c = (char)std::tolower((uint8_t)c);
	}
	return extension;
}

string FolderUtilities::GetFolderName(string filepath)
{
	size_t slash = filepath.find_last_of('/');
	return slash == string::npos ? "" : filepath.substr(0, slash);
}

string FolderUtilities::CombinePath(string folder, string filename)
{
	return folder.empty() ? filename : folder + "/" + filename;
}
