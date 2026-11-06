/****************************/
/*    NANOSAUR - MAIN 	*/
/* (c)1997 Pangea Software  */
/* By Brian Greenstone      */
/****************************/


/****************************/
/*    EXTERNALS             */
/****************************/

#include "game.h"
#include "profiling.h"

#ifdef PANGEA_ENABLE_SCRIPTING
#include "ScriptBindings.h"
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif


/****************************/
/*    PROTOTYPES            */
/****************************/

static void InitLevel(void);
static void CleanupLevel(void);
static void PlayLevel(void);
#ifdef __EMSCRIPTEN__
void EmscriptenGameFrameImpl(void* arg);
extern void EmscriptenGameFrameSafe(void* arg);  /* defined in Boot.cpp */
#endif


/****************************/
/*    CONSTANTS             */
/****************************/

#define	KILL_DELAY	4


/****************************/
/*    VARIABLES             */
/****************************/


Boolean		gGameOverFlag;
Boolean		gPlayerGotKilledFlag,gWonGameFlag;

Boolean		gSkipToLevel = false;
int			gStartLevelNum = LEVEL_NUM_0;
int gStartupExtremeOverride = -1;
char		gCustomTerrainFile[512] = {0};
Boolean		gFenceCollisionsDisabled = false;

#ifdef __EMSCRIPTEN__
static float	sEmscriptenKillDelay;
Boolean		gEmscriptenQuitRequested = false;
#endif

QD3DSetupOutputType		*gGameViewInfoPtr = nil;
static unsigned int		gScriptFrameNum = 0;

Byte		gDebugMode = 0;
Boolean		gIsInGame = false;

PrefsType	gGamePrefs;


//======================================================================================
//======================================================================================
//======================================================================================


void InitDefaultPrefs(void)
{
	SDL_memset(&gGamePrefs, 0, sizeof(gGamePrefs));
	SDL_snprintf(gGamePrefs.magic, sizeof(gGamePrefs.magic), "%s", PREFS_MAGIC);

	gGamePrefs.highQualityTextures = true;			// set the defaults
	gGamePrefs.canDoFog = true;
	gGamePrefs.shadows = true;
	gGamePrefs.dust = true;
	gGamePrefs.fullscreen = true;
	gGamePrefs.displayNum = 0;
	gGamePrefs.antialiasingLevel = 0;
	gGamePrefs.vsync = true;
	gGamePrefs.mainMenuHelp = true;
	gGamePrefs.extreme = false;
	gGamePrefs.music = true;
	gGamePrefs.ambientSounds = true;
	gGamePrefs.nanosaurTeethFix = true;
	gGamePrefs.whiteSky = true;

	SDL_memcpy(gGamePrefs.keys, kDefaultKeyBindings, sizeof(gGamePrefs.keys));
	_Static_assert(sizeof(kDefaultKeyBindings) == sizeof(gGamePrefs.keys), "size mismatch: default keybindings / prefs keybinings");
}

/*****************/
/* TOOLBOX INIT  */
/*****************/

void ToolBoxInit(void)
{
OSErr		iErr;

//	gMainAppRezFile = CurResFile();


			/* MAKE FSSPEC FOR DATA FOLDER */

	iErr = FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, ":Skeletons", &gDataSpec);
	if (iErr)
		DoFatalAlert("Cannot locate the Nanosaur Data folder.");

			/* LOAD QD3D & QT */
			
	QD3D_Boot();
	TextMesh_Init();


			/* INIT PREFERENCES */

	LoadPrefs();
	if (gStartupExtremeOverride >= 0)
		gGamePrefs.extreme = gStartupExtremeOverride != 0;

#ifdef __EMSCRIPTEN__
	// Fullscreen on the web requires user interaction; run windowed by default.
	gGamePrefs.fullscreen = false;
#endif
	SetFullscreenMode(true);
	SetProModeSettings(gGamePrefs.extreme);



			/* INIT SOME OF MY STUFF */

	InitSkeletonManager();
	InitSoundTools();
	Init3DMFManager();
	InitObjectManager();
	InitSpriteManager();
}


/***************** INIT LEVEL ************************/

static void InitLevel(void)
{
QD3DSetupInputType		viewDef;
TQ3ColorRGB		c1 = { 1.0, 1, 1 };
TQ3ColorRGB		c2 = { 1, .9, .6 };

	PlaySong(0,true);

			/* MAKE VIEW */

	QD3D_NewViewDef(&viewDef);
	
#if TWO_MEG_VERSION
	viewDef.view.paneClip.left 		+= 144;  
	viewDef.view.paneClip.right 	+= 32;  
	viewDef.view.paneClip.top		+= 40;  
	viewDef.view.paneClip.bottom 	+= 140;  
	viewDef.lights.ambientBrightness = 0.3;
#else	
	viewDef.view.paneClip.left 		+= 118;  
	viewDef.view.paneClip.right 	+= 12;  
	viewDef.view.paneClip.top		+= 9;  
	viewDef.view.paneClip.bottom 	+= 110;  
	viewDef.lights.ambientBrightness = 0.2;
#endif	
	viewDef.camera.hither 			= HITHER_DISTANCE;
	viewDef.camera.yon 				= YON_DISTANCE;
	viewDef.camera.fov 				= 1.0;
	viewDef.lights.fillColor[0] 	= c1;
	viewDef.lights.fillColor[1] 	= c2;
	viewDef.lights.fillBrightness[0] = 1.2;
	viewDef.lights.fillBrightness[1] = .4;

	viewDef.view.keepBackdropAspectRatio = gGamePrefs.force4x3;

	if (!gGamePrefs.whiteSky)
	{
		viewDef.view.clearColor.r = 0;
		viewDef.view.clearColor.g = 0;
		viewDef.view.clearColor.b = 0;
	}
	else
	{
		viewDef.view.clearColor.r = .95;
		viewDef.view.clearColor.g = .95;
		viewDef.view.clearColor.b = .75;
	}
	
	QD3D_SetupWindow(&viewDef, &gGameViewInfoPtr);
	QD3D_DrawScene(gGameViewInfoPtr, nil);


				/* INIT FLAGS */

	gGameOverFlag = false;
	gPlayerGotKilledFlag = false;
	gWonGameFlag = false;
	gMyHealth = 1.0;

		/* LOAD ART */

	MakeShadowTexture();

	#if defined(PANGEA_ENABLE_LEVEL_METADATA) && PANGEA_ENABLE_LEVEL_METADATA
	(void) LoadNanosaurMetadata();
	#endif
	LoadLevelArt(gStartLevelNum);

	QD3D_InitShards();	
	InitWeaponManager();
	InitItemsManager();
	InitMyInventory();	
	InitInfobar();

		
		/* INIT THE PLAYER */
			
	InitMyGuy();
	InitEnemyManager();	
					
			/* INIT CAMERA */
			
	MakeCameraEvent();
	
			/* PREP THE TERRAIN */

	InitTerrainManager();
	PrimeInitialTerrain();
	InitTimePortals();
	
	StartAmbientEffect();
}


/**************** CLEANUP LEVEL **********************/

static void CleanupLevel(void)
{
	StopAllEffectChannels();
	Render_FreezeFrameFadeOut();
	DeleteAllObjects();
	FreeAllSkeletonFiles(-1);
	DisposeTerrain();
	DisposeSpriteGroup(0);
	QD3D_DisposeShards();
	DeleteAll3DMFGroups();
	QD3D_DisposeWindowSetup(&gGameViewInfoPtr);
}

static void NotifyScriptLevelCompleteIfNeeded(void)
{
#ifdef PANGEA_ENABLE_SCRIPTING
	if (gWonGameFlag)
		NanosaurScript_OnLevelComplete(gStartLevelNum);
#endif
}


/**************** PLAY LEVEL ************************/

static void PlayLevel(void)
{
float killDelay = KILL_DELAY;						// time to wait after I'm dead before fading out
float	fps;
FSSpec	spec;

				/* INIT LEVEL */
				
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_LoadLevelConfig(gStartLevelNum);
#endif
	InitLevel();
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnLevelLoad(gStartLevelNum);
#endif

	gGameOverFlag = false;
	gIsInGame = true;
	gScriptFrameNum = 0;

	MakeFadeEvent(true);
	QD3D_CalcFramesPerSecond();
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnLevelStart(gStartLevelNum);
#endif
		

		/******************/
		/* MAIN GAME LOOP */
		/******************/
	
	while(true)
	{
		StartProfilePhase(PROFILE_PHASE_INPUT);
		fps = gFramesPerSecondFrac;
		
		UpdateInput();


				/* MOVE OBJECTS */
				
			StartProfilePhase(PROFILE_PHASE_GAME_LOGIC);
#ifdef PANGEA_ENABLE_SCRIPTING
			NanosaurScript_OnFrame(gStartLevelNum, gScriptFrameNum++, gFramesPerSecondFrac, 0.0f);
#endif
			CalcPlayerKeyControls();
		MoveObjects();
#ifdef PANGEA_ENABLE_SCRIPTING
		PangeaScript_UpdateAttachments();
#endif
		QD3D_MoveShards();

				/* SPECIFIC MAINTENANCE */
				
		UpdateLavaTextureAnimation();
		UpdateWaterTextureAnimation();
		DecAsteroidTimer();
	
	
				/* DRAW OBJECTS & TERRAIN */
					
		DoMyTerrainUpdate();

		UpdateInfobar();

		QD3D_DrawScene(gGameViewInfoPtr,DrawTerrain);

		QD3D_CalcFramesPerSecond();

				
			/* SEE IF PAUSE GAME */

		if (GetNewNeedState(kNeed_UIPause)						// see if pause/abort
			|| IsCmdQPressed())
		{
			DoPaused();
		}


			/* CHECK CHEAT KEYS */
			
		if (GetSDLKeyState(SDL_SCANCODE_F15) || GetSDLKeyState(SDL_SCANCODE_F12))
		{
			if (GetNewSDLKeyState(SDL_SCANCODE_F1))				// get health
				GetHealth(1);
			else
			if (GetNewSDLKeyState(SDL_SCANCODE_F2))				// get shield
				StartMyShield(gPlayerObj);
			else
			if (GetNewSDLKeyState(SDL_SCANCODE_F3))				// get full weaponry
				GetCheatWeapons();
			else
			if (GetNewSDLKeyState(SDL_SCANCODE_F4))				// get all eggs
				GetAllEggsCheat();
			else
			if (GetNewSDLKeyState(SDL_SCANCODE_F5))				// get fuel
			{
				gFuel = MAX_FUEL_CAPACITY;
				gInfobarUpdateBits |= UPDATE_FUEL;
			}
				
		}

		if (GetNewSDLKeyState(SDL_SCANCODE_F8))
		{
			if (++gDebugMode > 2)
				gDebugMode = 0;
		}

			/* SEE IF GAME ENDED */				
		
		if (gGameOverFlag)
			break;
			
			
			/* SEE IF GOT KILLED */
				
		if (gPlayerGotKilledFlag
#ifdef PANGEA_ENABLE_SCRIPTING
			&& !PangeaScript_RulesAreScriptControlled()
#endif
			)
		{
			killDelay -= fps;					
			if (killDelay < 0.0f)				// see if time to reset player
			{
				ResetPlayer();					// reset player
				killDelay = KILL_DELAY;			// reset kill timer for next death
			}
		}	
		ResetProfilingForFrame();
	}

	gIsInGame = false;
	NotifyScriptLevelCompleteIfNeeded();

				/* CLEANUP */
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnLevelUnload(gStartLevelNum);
#endif
	CleanupLevel();


			/* PLAY WIN MOVIE */
	
	if (gWonGameFlag)
	{
		FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, ":Movies:Win.mov", &spec);
		PlayAMovie(&spec);
	}
	
			/* PLAY LOSE MOVIE */
	else
	{
		FSMakeFSSpec(gDataSpec.vRefNum, gDataSpec.parID, ":Movies:Lose.mov", &spec);
		PlayAMovie(&spec);
	}


			/* DO HIGH SCORES */
		
	if (!gSongPlayingFlag)						// make sure music is going
		PlaySong(1,true);		
		
	ShowHighScoresScreen(gScore);
}



/************************************************************/
/******************** PROGRAM MAIN ENTRY  *******************/
/************************************************************/


void GameMain(void)
{
unsigned long	someLong;

				/**************/
				/* BOOT STUFF */
				/**************/
				
	ToolBoxInit();
	InitProfiling();
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_Init();
#endif
 	 		 	 		
 	InitInput();

	GetDateTime ((unsigned long *)(&someLong));		// init random seed
	SetMyRandomSeed(someLong);

#ifndef __EMSCRIPTEN__
	ShowCharity();
#endif

	LoadSoundBank();								// load sound bank for entire game

#ifdef __EMSCRIPTEN__
		// In WebAssembly mode: skip menus, go straight to gameplay.
		// emscripten_set_main_loop_arg (simulate_infinite_loop=1) will not return.
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_LoadLevelConfig(gStartLevelNum);
#endif
	InitLevel();
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnLevelLoad(gStartLevelNum);
#endif
	sEmscriptenKillDelay = KILL_DELAY;
	gScriptFrameNum = 0;
	MakeFadeEvent(true);
	QD3D_CalcFramesPerSecond();
#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnLevelStart(gStartLevelNum);
#endif
	emscripten_set_main_loop_arg(EmscriptenGameFrameSafe, NULL, 0, 1);
#else
	if (gSkipToLevel)
	{
		while(true)
			PlayLevel();
	}

	while(true)
	{
		DoPangeaLogo();
		DoTitleScreen();
		DoMainMenu();
		PlayLevel();
	}
#endif
}

#ifdef __EMSCRIPTEN__
/**************** EMSCRIPTEN PER-FRAME CALLBACK ************************/
//
// EmscriptenGameFrameImpl contains the actual per-frame game logic.
// It is called from a C++ exception-safe wrapper defined in Boot.cpp
// (EmscriptenGameFrameSafe) to catch Pomme::QuitRequest and other
// C++ exceptions that would otherwise abort the WASM runtime.
//

void EmscriptenGameFrameImpl(void* arg)
{
	(void) arg;

	if (gEmscriptenQuitRequested)
	{
#ifdef PANGEA_ENABLE_SCRIPTING
		NanosaurScript_OnLevelUnload(gStartLevelNum);
#endif
		CleanupLevel();
		gIsInGame = false;
		emscripten_cancel_main_loop();
		return;
	}

	float fps = gFramesPerSecondFrac;

	UpdateInput();

#ifdef PANGEA_ENABLE_SCRIPTING
	NanosaurScript_OnFrame(gStartLevelNum, gScriptFrameNum++, gFramesPerSecondFrac, 0.0f);
#endif
	CalcPlayerKeyControls();
	MoveObjects();
#ifdef PANGEA_ENABLE_SCRIPTING
	PangeaScript_UpdateAttachments();
#endif
	QD3D_MoveShards();

	UpdateLavaTextureAnimation();
	UpdateWaterTextureAnimation();
	DecAsteroidTimer();

	DoMyTerrainUpdate();
	UpdateInfobar();
	QD3D_DrawScene(gGameViewInfoPtr, DrawTerrain);
	QD3D_CalcFramesPerSecond();


		/* CHECK CHEAT KEYS */

	if (GetSDLKeyState(SDL_SCANCODE_F15) || GetSDLKeyState(SDL_SCANCODE_F12))
	{
		if (GetNewSDLKeyState(SDL_SCANCODE_F1))
			GetHealth(1);
		else
		if (GetNewSDLKeyState(SDL_SCANCODE_F2))
			StartMyShield(gPlayerObj);
		else
		if (GetNewSDLKeyState(SDL_SCANCODE_F3))
			GetCheatWeapons();
		else
		if (GetNewSDLKeyState(SDL_SCANCODE_F4))
			GetAllEggsCheat();
		else
		if (GetNewSDLKeyState(SDL_SCANCODE_F5))
		{
			gFuel = MAX_FUEL_CAPACITY;
			gInfobarUpdateBits |= UPDATE_FUEL;
		}
	}


		/* SEE IF GAME ENDED - RESTART LEVEL */

	if (gGameOverFlag)
	{
#ifdef PANGEA_ENABLE_SCRIPTING
		NotifyScriptLevelCompleteIfNeeded();
		NanosaurScript_OnLevelUnload(gStartLevelNum);
#endif
		CleanupLevel();
		sEmscriptenKillDelay = KILL_DELAY;
		gGameOverFlag = false;
		gPlayerGotKilledFlag = false;
		gWonGameFlag = false;
		gScore = 0;
#ifdef PANGEA_ENABLE_SCRIPTING
		NanosaurScript_LoadLevelConfig(gStartLevelNum);
#endif
		InitLevel();
#ifdef PANGEA_ENABLE_SCRIPTING
		NanosaurScript_OnLevelLoad(gStartLevelNum);
#endif
		MakeFadeEvent(true);
		QD3D_CalcFramesPerSecond();
		gScriptFrameNum = 0;
#ifdef PANGEA_ENABLE_SCRIPTING
		NanosaurScript_OnLevelStart(gStartLevelNum);
#endif
		return;
	}


		/* SEE IF GOT KILLED */

	if (gPlayerGotKilledFlag
#ifdef PANGEA_ENABLE_SCRIPTING
		&& !PangeaScript_RulesAreScriptControlled()
#endif
		)
	{
		sEmscriptenKillDelay -= fps;
		if (sEmscriptenKillDelay < 0.0f)
		{
			ResetPlayer();
			sEmscriptenKillDelay = KILL_DELAY;
		}
	}
}

// EmscriptenGameFrameSafe is the actual callback registered with
// emscripten_set_main_loop_arg.  It is defined in Boot.cpp (C++) so
// it can wrap EmscriptenGameFrameImpl in a try/catch block.
extern void EmscriptenGameFrameSafe(void* arg);
#endif
