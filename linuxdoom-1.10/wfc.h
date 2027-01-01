// Optional Experiment 002 entry points.
#ifndef WFC_H
#define WFC_H
#define WFC_DRAWSEGS 768
#define WFC_PLANES 768
int WFC_Active(void);
void WFC_Load(int map);
void WFC_Tick(void);
int WFC_Key(int key);
void WFC_Frame(void);
#endif
