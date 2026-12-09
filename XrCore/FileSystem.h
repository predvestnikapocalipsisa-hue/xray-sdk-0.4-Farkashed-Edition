//----------------------------------------------------
// file: FileSystem.h
//----------------------------------------------------

#ifndef FileSystemH
#define FileSystemH

#define BACKUP_FILE_LEVEL 5

// The editor replaces the Windows file dialogs with its own. The buffer holds the initial name and
// receives the answer: a path, or for several files "path1,path2" (as GetOpenName gives them).
// patterns: the extensions of the FS path ("*.dds;*.tga"), nullptr for all files; filterIndex as start_flt_ext.
typedef bool (*FileDialogHook)(bool save, bool multiple, LPCSTR initialDir, LPCSTR caption, LPCSTR patterns,
	int filterIndex, LPSTR buffer, int bufferSize);

class XRCORE_API EFS_Utils
{
protected:
	bool GetOpenNameInternal(HWND hWnd, LPCSTR initial, LPSTR buffer, int sz_buf, bool bMulti = false, LPCSTR offset = 0, int start_flt_ext = -1);

public:
	// nullptr gives the Windows dialogs back
	static void SetFileDialogHook(FileDialogHook hook);

	EFS_Utils();
	virtual ~EFS_Utils();
	void _initialize() {}
	void _destroy() {}

	LPCSTR GenerateName(LPCSTR base_path, LPCSTR base_name, LPCSTR def_ext, LPSTR out_name, u32 const out_name_size);

	bool GetOpenName(HWND hWnd, LPCSTR initial, string_path &buffer, int sz_buf, bool bMulti = false, LPCSTR offset = 0, int start_flt_ext = -1);
	bool GetOpenName(HWND hWnd, LPCSTR initial, xr_string &buf, bool bMulti = false, LPCSTR offset = 0, int start_flt_ext = -1);

	bool GetSaveName(LPCSTR initial, string_path &buffer, LPCSTR offset = 0, int start_flt_ext = -1);
	bool GetSaveName(LPCSTR initial, xr_string &buf, LPCSTR offset = 0, int start_flt_ext = -1);

	void MarkFile(LPCSTR fn, bool bDeleteSource);

	xr_string AppendFolderToName(xr_string &tex_name, int depth, BOOL full_name);

	LPCSTR AppendFolderToName(LPSTR tex_name, u32 const tex_name_size, int depth, BOOL full_name);
	LPCSTR AppendFolderToName(LPCSTR src_name, LPSTR dest_name, u32 const dest_name_size, int depth, BOOL full_name);

	xr_string ChangeFileExt(LPCSTR src, LPCSTR ext);
	xr_string ChangeFileExt(const xr_string &src, LPCSTR ext);

	xr_string ExtractFileName(LPCSTR src);
	xr_string ExtractFilePath(LPCSTR src);
	xr_string ExtractFileExt(LPCSTR src);
	xr_string ExcludeBasePath(LPCSTR full_path, LPCSTR excl_path);
};
extern XRCORE_API EFS_Utils *xr_EFS;
#define EFS (*xr_EFS)

#endif /*_INCDEF_FileSystem_H_*/
