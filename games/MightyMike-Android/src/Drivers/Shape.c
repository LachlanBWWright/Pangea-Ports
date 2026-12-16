/****************************/
/*     SHAPE MANAGER        */
/* (c)1994 Pangea Software  */
/* By Brian Greenstone      */
/****************************/


/***************/
/* EXTERNALS   */
/***************/
#include "myglobals.h"
#include "window.h"
#include "playfield.h"
#include "object.h"
#include "misc.h"
#include "shape.h"
#include "externs.h"

#ifdef PANGEA_ENABLE_SCRIPTING
#include "objecttypes.h"
#ifdef PANGEA_ENABLE_SCRIPTING
#include "ScriptBindings.h"
#endif
#endif

/****************************/
/*    PROTOTYPES            */
/****************************/

static void DrawPFSprite(ObjNode *theNodePtr);
static void ErasePFSprite(ObjNode *theNodePtr);

static uint16_t ReadShapeTableU16(const uint8_t* data)
{
	return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

static int32_t ReadShapeTableI32(const uint8_t* data)
{
	return (int32_t)(((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
		((uint32_t)data[2] << 8) | data[3]);
}

static bool ShapeRange(size_t size, size_t base, int32_t offset, size_t length)
{
	int64_t start = (int64_t)base + offset;
	return start >= 0 && (uint64_t)start <= size && length <= size - (size_t)start;
}

static int32_t ReadShapeNativeI32(const void* data)
{
	int32_t value;
	memcpy(&value, data, sizeof(value));
	return value;
}

static int32_t ReadUnpackedShapeOffset(const void* data)
{
	int32_t offset;
	SDL_memcpy(&offset, data, sizeof(offset));
	return offset;
}

static int32_t UnpackShapeI32(void* data)
{
	int32_t value = ReadShapeTableI32(data);
	memcpy(data, &value, sizeof(value));
	return value;
}

static int16_t UnpackShapeI16(void* data)
{
	int16_t value = (int16_t)ReadShapeTableU16(data);
	memcpy(data, &value, sizeof(value));
	return value;
}

static bool IsShapeValid(const uint8_t* data, size_t size, size_t base)
{
	if (!ShapeRange(size, base, 0, 10)) return false;
	int32_t frameList = ReadShapeTableI32(data + base + 2);
	int32_t animList = ReadShapeTableI32(data + base + 6);
	if (!ShapeRange(size, base, frameList, 2) || !ShapeRange(size, base, animList, 2)) return false;
	uint16_t frames = ReadShapeTableU16(data + base + frameList);
	uint16_t animations = ReadShapeTableU16(data + base + animList);
	if (frames > INT16_MAX || animations > INT16_MAX ||
		!ShapeRange(size, base, frameList, 2 + (size_t)frames * 4) ||
		!ShapeRange(size, base, animList, 2 + (size_t)animations * 4)) return false;
	for (uint16_t i = 0; i < frames; i++)
	{
		int32_t offset = ReadShapeTableI32(data + base + frameList + 2 + i * 4);
		if (!ShapeRange(size, base, offset, 16)) return false;
		const uint8_t* frame = data + base + offset;
		uint16_t width = ReadShapeTableU16(frame), height = ReadShapeTableU16(frame + 2);
		int32_t maskOffset = ReadShapeTableI32(frame + 12);
		if (width > INT16_MAX || height > INT16_MAX ||
			!ShapeRange(size, base, ReadShapeTableI32(frame + 8), (size_t)width * height) ||
			(maskOffset && !ShapeRange(size, base, maskOffset, (size_t)width * height))) return false;
	}
	for (uint16_t i = 0; i < animations; i++)
	{
		int32_t offset = ReadShapeTableI32(data + base + animList + 2 + i * 4);
		if (!ShapeRange(size, base, offset, 1)) return false;
		if (!ShapeRange(size, base, offset, 1 + (size_t)data[base + offset] * 4)) return false;
	}
	return true;
}

static bool IsShapeTableHeaderValid(Handle shapeTable)
{
	const uint8_t* data = (const uint8_t*)*shapeTable;
	size_t size = (size_t)GetHandleSize(shapeTable);
	int32_t colorOffset;
	int32_t shapeListOffset;
	uint16_t colorCount;
	uint16_t shapeCount;

	if (!data || size < 8) return false;
	colorOffset = ReadShapeTableI32(data);
	if (colorOffset < 0 || (size_t)colorOffset + 2 > size) return false;
	colorCount = ReadShapeTableU16(data + colorOffset);
	if (colorCount > 256 || (size_t)colorOffset + 2 + (size_t)colorCount * sizeof(RGBColor) > size) return false;
	shapeListOffset = ReadShapeTableI32(data + SF_HEADER__SHAPE_LIST);
	if (shapeListOffset < 0 || (size_t)shapeListOffset + 2 > size) return false;
	shapeCount = ReadShapeTableU16(data + shapeListOffset);
	if (shapeCount > MAX_SHAPES_IN_FILE ||
		(size_t)shapeListOffset + 2 + (size_t)shapeCount * sizeof(int32_t) > size) return false;
	for (uint16_t i = 0; i < shapeCount; i++)
	{
		int32_t offset = ReadShapeTableI32(data + shapeListOffset + 2 + i * 4);
		if (offset < 0 || !IsShapeValid(data, size, (size_t)offset)) return false;
	}
	return true;
}

static Handle LoadShapeFile(const char* path)
{
	Handle packed = LoadRawFile(path);
	if (!packed) return nil;
	size_t size = (size_t)GetHandleSize(packed);
	const uint8_t* bytes = (const uint8_t*)*packed;
	int32_t length = size >= 8 ? ReadShapeTableI32(bytes) : -1;
	int32_t compression = size >= 8 ? ReadShapeTableI32(bytes + 4) : -1;
	Handle output = nil;
	if (length <= 0 || length > 64 * 1024 * 1024) goto done;
	output = NewHandle(length);
	if (!output) goto done;
	size_t source = 8, destination = 0;
	uint8_t* data = (uint8_t*)*output;
	if (compression == 2)
	{
		if (size - 8 != (size_t)length) goto invalid;
		memcpy(data, bytes + 8, length);
		goto done;
	}
	if (compression != 0 && compression != 6) goto invalid;
	while (source < size && destination < (size_t)length)
	{
		uint8_t control = bytes[source++];
		size_t unit = compression == 6 ? 2 : 1;
		bool repeated = (control & 128) != 0;
		size_t count = compression == 0 && repeated ? 257 - control : (control & 127) + 1;
		size_t inputLength = repeated ? unit : count * unit;
		if (inputLength > size - source || count * unit > (size_t)length - destination) goto invalid;
		for (size_t i = 0; i < count; i++)
			memcpy(data + destination + i * unit, bytes + source + (repeated ? 0 : i * unit), unit);
		source += inputLength;
		destination += count * unit;
	}
	if (source != size || destination != (size_t)length) goto invalid;
	goto done;
invalid:
	DisposeHandle(output);
	output = nil;
done:
	DisposeHandle(packed);
	return output;
}

/****************************/
/*    CONSTANTS             */
/****************************/

/**********************/
/*     VARIABLES      */
/**********************/

Handle	gShapeTableHandle[MAX_SHAPE_GROUPS] = {nil};

Ptr		gSHAPE_HEADER_Ptrs[MAX_SHAPE_GROUPS][MAX_SHAPES_IN_FILE];			// holds ptr to each shape type's SHAPE_HEADER

static	short		gNumShapesInFile[MAX_SHAPE_GROUPS];

ObjNode	*gMostRecentShape = nil;


/************************ MAKE NEW SHAPE ***********************/
//
// MAKE NEW SHAPE OBJECT & RETURN PTR TO IT
//

ObjNode *MakeNewShape(long groupNum, long type, long subType, short x, short y, short z, void (*moveCall)(void), Boolean pfRelativeFlag)
{
ObjNode	*newSpritePtr;
Ptr		tempPtr;
int32_t	offset;
	long	resolvedGroupNum = groupNum;

#if PANGEA_SAFE_ITEM_LOADING
	if (groupNum == GROUP_AREA_SPECIFIC)
		resolvedGroupNum = gActiveAreaShapeGroup;
	else if (groupNum == GROUP_AREA_SPECIFIC2)
		resolvedGroupNum = gActiveAreaShapeGroup2;

	if (resolvedGroupNum < 0 || resolvedGroupNum >= MAX_SHAPE_GROUPS
		|| type < 0 || type >= MAX_SHAPES_IN_FILE
		|| gSHAPE_HEADER_Ptrs[resolvedGroupNum][type] == nil)
		return nil;
#endif

	if (groupNum >= MAX_SHAPE_GROUPS)										// see if legal group
		DoFatalAlert("Illegal shape group #");

	newSpritePtr = MakeNewObject(SPRITE_GENRE,x,y,z,moveCall);

	if (newSpritePtr == nil)								// return nil if no object
		return(nil);

	newSpritePtr->Type = type;								// set sprite type
	newSpritePtr->SubType = subType;						// set sprite subtype
	newSpritePtr->SpriteGroupNum = resolvedGroupNum;				// set which sprite group it belongs to
	newSpritePtr->UpdateBoxFlag = !pfRelativeFlag;			// no box if PF relative
	newSpritePtr->DrawFlag = 								// init flags
	newSpritePtr->EraseFlag =
	newSpritePtr->AnimFlag =
	newSpritePtr->TileMaskFlag = true;						// use tile masks (if applicable)
	newSpritePtr->PFCoordsFlag = pfRelativeFlag;			// set if playfield coords or not
	newSpritePtr->YOffset.L = 0;							// assume no draw offset

	if (newSpritePtr->PFCoordsFlag)
	{
		newSpritePtr->drawBox.left =						// init draw box coords
		newSpritePtr->drawBox.right =
		newSpritePtr->drawBox.top =
		newSpritePtr->drawBox.bottom = 0;
	}
	else
	{
		newSpritePtr->drawBox.left		= x-2 + gScreenXOffset;
		newSpritePtr->drawBox.right		= x+2 + gScreenXOffset;
		newSpritePtr->drawBox.top		= y-2 + gScreenYOffset;
		newSpritePtr->drawBox.bottom	= y+2 + gScreenYOffset;
	}

	newSpritePtr->AnimSpeed = 								// init animation stuff
	newSpritePtr->AnimConst = 0x100;
	newSpritePtr->AnimLine =
	newSpritePtr->CurrentFrame =							// set to 0 just to be safe!!!
	newSpritePtr->AnimCount = 0;

	newSpritePtr->DZ = 0;

	newSpritePtr->ClipNum = CLIP_REGION_PLAYFIELD;			// assume clip to playfield

	newSpritePtr->SHAPE_HEADER_Ptr = tempPtr =
				gSHAPE_HEADER_Ptrs[resolvedGroupNum][type];			// set ptr to SHAPE_HEADER

						/* INIT PTR TO ANIM_LIST */

	offset = ReadUnpackedShapeOffset(tempPtr + SHAPE_HEADER_ANIM_LIST);

	newSpritePtr->AnimsList = tempPtr+offset+2;				// set ptr to ANIM_LIST
															// but skip 1st word: #anims!!!!

	AnimateASprite(newSpritePtr);							// initialize anim by calling it

	gMostRecentShape = newSpritePtr;

#ifdef PANGEA_ENABLE_SCRIPTING
	if (newSpritePtr)
	{
		const char* nativeId = NULL;
		const char* category = NULL;
		if (groupNum == GROUP_MAIN)
		{
			if (type == ObjType_MyGuy)
			{
				nativeId = "mightymike.player";
				category = "player";
			}
			else if (type == ObjType_Bunny)
			{
				nativeId = "mightymike.bunny";
				category = "pickup";
			}
		}
		else if (groupNum == GROUP_AREA_SPECIFIC)
		{
			if (gSceneNum == SCENE_JURASSIC)
			{
				if (type == ObjType_Caveman) { nativeId = "mightymike.enemy.caveman"; category = "enemy"; }
				else if (type == ObjType_Triceratops) { nativeId = "mightymike.enemy.triceratops"; category = "enemy"; }
				else if (type == ObjType_Turtle) { nativeId = "mightymike.enemy.turtle"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_CANDY)
			{
				if (type == ObjType_ChocBunny) { nativeId = "mightymike.enemy.chocbunny"; category = "enemy"; }
				else if (type == ObjType_GBread) { nativeId = "mightymike.enemy.gingerbread"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_FAIRY)
			{
				if (type == ObjType_Witch) { nativeId = "mightymike.enemy.witch"; category = "enemy"; }
				else if (type == ObjType_Dragon) { nativeId = "mightymike.enemy.dragon"; category = "enemy"; }
				else if (type == ObjType_Giant) { nativeId = "mightymike.enemy.giant"; category = "enemy"; }
				else if (type == ObjType_BBWolf) { nativeId = "mightymike.enemy.bbwolf"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_CLOWN)
			{
				if (type == ObjType_Clown) { nativeId = "mightymike.enemy.clown"; category = "enemy"; }
				else if (type == ObjType_MagicHat) { nativeId = "mightymike.enemy.magichat"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_BARGAIN)
			{
				if (type == ObjType_8Ball) { nativeId = "mightymike.enemy.8ball"; category = "enemy"; }
				else if (type == ObjType_BadBattery) { nativeId = "mightymike.enemy.battery"; category = "enemy"; }
				else if (type == ObjType_Slinky) { nativeId = "mightymike.enemy.slinky"; category = "enemy"; }
				else if (type == ObjType_BargainHealth) { nativeId = "mightymike.healthPow"; category = "pickup"; }
			}
		}
		else if (groupNum == GROUP_AREA_SPECIFIC2)
		{
			if (gSceneNum == SCENE_JURASSIC)
			{
				if (type == ObjType_BabyDino) { nativeId = "mightymike.enemy.babydino"; category = "enemy"; }
				else if (type == ObjType_Rex) { nativeId = "mightymike.enemy.rex"; category = "enemy"; }
				else if (type == ObjType_DinoEgg) { nativeId = "mightymike.enemy.dinoegg"; category = "enemy"; }
				else if (type == ObjType_JurassicHealth) { nativeId = "mightymike.healthPow"; category = "pickup"; }
				else if (type == ObjType_JurassicKeys) { nativeId = "mightymike.key"; category = "pickup"; }
			}
			else if (gSceneNum == SCENE_CANDY)
			{
				if (type == ObjType_RedGummy) { nativeId = "mightymike.enemy.gummybear"; category = "enemy"; }
				else if (type == ObjType_Carmel) { nativeId = "mightymike.enemy.caramel"; category = "enemy"; }
				else if (type == ObjType_LemonDrop) { nativeId = "mightymike.enemy.lemondrop"; category = "enemy"; }
				else if (type == ObjType_CandyHealth) { nativeId = "mightymike.healthPow"; category = "pickup"; }
				else if (type == ObjType_CandyKeys) { nativeId = "mightymike.key"; category = "pickup"; }
				else if (type == ObjType_Mint) { nativeId = "mightymike.enemy.mint"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_FAIRY)
			{
				if (type == ObjType_Spider) { nativeId = "mightymike.enemy.spider"; category = "enemy"; }
				else if (type == ObjType_Soldier) { nativeId = "mightymike.enemy.soldier"; category = "enemy"; }
				else if (type == ObjType_FairyHealth) { nativeId = "mightymike.healthPow"; category = "pickup"; }
				else if (type == ObjType_FairyKeys) { nativeId = "mightymike.key"; category = "pickup"; }
			}
			else if (gSceneNum == SCENE_CLOWN)
			{
				if (type == ObjType_FlowerClown) { nativeId = "mightymike.enemy.flowerclown"; category = "enemy"; }
				else if (type == ObjType_ClownHealth) { nativeId = "mightymike.healthPow"; category = "pickup"; }
				else if (type == ObjType_ClownKeys) { nativeId = "mightymike.key"; category = "pickup"; }
				else if (type == ObjType_ClownCar) { nativeId = "mightymike.enemy.clowncar"; category = "enemy"; }
			}
			else if (gSceneNum == SCENE_BARGAIN)
			{
				if (type == ObjType_Robot) { nativeId = "mightymike.enemy.robot"; category = "enemy"; }
				else if (type == ObjType_Doggy) { nativeId = "mightymike.enemy.doggy"; category = "enemy"; }
				else if (type == ObjType_BargainKeys) { nativeId = "mightymike.key"; category = "pickup"; }
				else if (type == ObjType_Top) { nativeId = "mightymike.enemy.top"; category = "enemy"; }
			}
		}

		if (nativeId && category)
		{
			MikeScript_RegisterObject(newSpritePtr, nativeId, category);
		}
	}
#endif

	return (newSpritePtr);									// return ptr to new sprite node
}



/************************ LOAD SHAPE TABLE *****************/

void LoadShapeTable(const char* fileName, long groupNum)
{
	if (groupNum < 0 || groupNum >= MAX_SHAPE_GROUPS) return;
	gNumShapesInFile[groupNum] = 0;
					/* THE REAL WORK */

	if (gShapeTableHandle[groupNum] != nil)						// see if zap existing shapetable
	{
		DisposeHandle(gShapeTableHandle[groupNum]);
		SDL_memset(gSHAPE_HEADER_Ptrs[groupNum], 0, sizeof(gSHAPE_HEADER_Ptrs[groupNum]));
	}

	gShapeTableHandle[groupNum] = LoadShapeFile(fileName);
	if (gShapeTableHandle[groupNum] == nil)
		return;
	if (!IsShapeTableHeaderValid(gShapeTableHandle[groupNum]))
	{
		DisposeHandle(gShapeTableHandle[groupNum]);
		gShapeTableHandle[groupNum] = nil;
		SDL_memset(gSHAPE_HEADER_Ptrs[groupNum], 0, sizeof(gSHAPE_HEADER_Ptrs[groupNum]));
		return;
	}

	Ptr shapeTablePtr = *gShapeTableHandle[groupNum];						// get ptr to shape table
	Handle original = NewHandle(GetHandleSize(gShapeTableHandle[groupNum]));
	if (!original)
	{
		ZapShapeTable(groupNum);
		return;
	}
	memcpy(*original, shapeTablePtr, GetHandleSize(original));
	const uint8_t* source = (const uint8_t*)*original;

	int32_t offsetToColorTable = UnpackShapeI32(shapeTablePtr);

	int16_t colorListSize = UnpackShapeI16(shapeTablePtr + offsetToColorTable);
	GAME_ASSERT(colorListSize >= 0 && colorListSize <= 256);

#if 0
	/****************************** BUILD SHAPE PALETTE ********************/
	// Source port note: Mighty Mike always sets palette colors from image files, never from shape
	// files. Furthermore, the game's shape files never seem to actually define palette colors.

	if (usePalFlag)															// get shape table's pal going
	{
				/* BYTESWAP COLORS IN PALETTE */

		RGBColor* colorEntryPtr = (RGBColor *)(shapeTablePtr + offsetToColorTable + 2);	// point to color list
		ByteswapStructs("3H", sizeof(RGBColor), colorListSize, colorEntryPtr);

				/* BUILD THE PALETTE */

		for (int i = 0; i < colorListSize; i++)
		{
			RGBColor rgbColor = *colorEntryPtr++;					// get color
			gGamePalette[i] = RGBColorToU32(&rgbColor);				// set color
		}

				/* IF <256, THEN FORCE LAST COLOR TO BLACK */

		if (colorListSize < 256)
		{
			RGBColor black = {0,0,0};
			gGamePalette[255] = RGBColorToU32(&black);				// set color
		}
	}
#endif

 	/***************** CREATE SHAPE HEADER POINTERS ********************/
	//
	// This is called whenever a shape table is moved in memory or loaded
	//

	int32_t offsetToShapeList = ReadShapeTableI32(source + SF_HEADER__SHAPE_LIST);
	UnpackShapeI32(shapeTablePtr + SF_HEADER__SHAPE_LIST);

	Ptr shapeList = shapeTablePtr + offsetToShapeList;				// get ptr to SHAPE_LIST

	gNumShapesInFile[groupNum] = ReadShapeTableU16(source + offsetToShapeList);
	UnpackShapeI16(shapeList);
	shapeList += 2;

	Ptr offsetsToShapeHeaders = shapeList;
	for (int i = 0; i < gNumShapesInFile[groupNum]; i++)
	{
		int32_t shapeOffset = ReadShapeTableI32(source + offsetToShapeList + 2 + i * 4);
		Ptr shapeBase = shapeTablePtr + shapeOffset;
		const uint8_t* sourceShape = source + shapeOffset;

		gSHAPE_HEADER_Ptrs[groupNum][i] = shapeBase;	// save ptr to SHAPE_HEADER

		int32_t offsetToFrameList = ReadShapeTableI32(sourceShape + 2);
		int16_t numFrames = ReadShapeTableU16(sourceShape + offsetToFrameList);
		UnpackShapeI32(shapeBase + 2);
		UnpackShapeI16(shapeBase + offsetToFrameList);
		int32_t* offsetsToFrameData	= (int32_t*) (shapeBase + offsetToFrameList + 2);
		UnpackIntsBE(4, numFrames, offsetsToFrameData);

		for (int f = 0; f < numFrames; f++)
		{
			Ptr frameBase = shapeBase + ReadShapeTableI32(sourceShape + offsetToFrameList + 2 + f * 4);

			UnpackStructs(">hhhhll", 16, 1, frameBase);	// See struct FrameHeader
		}

		int32_t offsetToAnimList = ReadShapeTableI32(sourceShape + 6);
		int16_t numAnims = ReadShapeTableU16(sourceShape + offsetToAnimList);
		UnpackShapeI32(shapeBase + 6);
		UnpackShapeI16(shapeBase + offsetToAnimList);
		int32_t* offsetsToAnimData	= (int32_t*) (shapeBase + offsetToAnimList + 2);
		UnpackIntsBE(4, numAnims, offsetsToAnimData);

		for (int a = 0; a < numAnims; a++)
		{
			int32_t animationOffset = ReadShapeTableI32(sourceShape + offsetToAnimList + 2 + a * 4);
			Ptr animBase = shapeBase + animationOffset;

			uint8_t numCommands = sourceShape[animationOffset];

			for (int word = 0; word < numCommands * 2; word++)
				UnpackShapeI16(animBase + 1 + word * sizeof(int16_t));
			/*
			for (int cmd = 0; cmd < numCommands; cmd++)
			{
				Ptr commandBase = animBase + 1 + 4*cmd;
				int16_t opcode	= Byteswap16Signed(commandBase + 0);
				int16_t operand	= Byteswap16Signed(commandBase + 2);
			}
			*/
		}

//		SDL_Log("Num Anims: %d    Num Frames: %d", numAnims, numFrames);
	}
	DisposeHandle(original);
}

/************************ GET FRAME HEADER ********************/

const FrameHeader* GetFrameHeader(
		long groupNum,
		long shapeNum,
		long frameNum,
		const uint8_t** outPixelPtr,
		const uint8_t** outMaskPtr)
{
	const uint8_t*		shapePtr;
	const FrameList*	fl;
	const FrameHeader*	fh;

	GAME_ASSERT_MESSAGE(groupNum < MAX_SHAPE_GROUPS, "Illegal Group #");
	GAME_ASSERT_MESSAGE(shapeNum < gNumShapesInFile[groupNum], "Illegal Shape #");

			/* GET FRAME HEADER */

	shapePtr = (const uint8_t*) gSHAPE_HEADER_Ptrs[groupNum][shapeNum];		// get ptr to SHAPE_HEADER
	GAME_ASSERT(shapePtr);

	int32_t offsetToFrameList = ReadShapeNativeI32(shapePtr + 2);
	fl = (const FrameList*) (shapePtr + offsetToFrameList);

	GAME_ASSERT_MESSAGE(frameNum < fl->numFrames, "Illegal Frame #");		// get ptr to FRAME_HEADER
	fh = (const FrameHeader*) (shapePtr + fl->frameHeaderOffsets[frameNum]);

	GAME_ASSERT(HandleBoundsCheck(gShapeTableHandle[groupNum], (Ptr) fh));

			/* STORE PTR TO PIXEL DATA */

	if (outPixelPtr)
	{
		*outPixelPtr = shapePtr + fh->pixelOffset;
		GAME_ASSERT(HandleBoundsCheck(gShapeTableHandle[groupNum], (Ptr) *outPixelPtr));
	}

			/* STORE PTR TO MASK DATA */

	if (outMaskPtr)
	{
		*outMaskPtr = shapePtr + fh->maskOffset;
		GAME_ASSERT(HandleBoundsCheck(gShapeTableHandle[groupNum], (Ptr) *outMaskPtr));
	}

			/* RETURN PTR TO FRAME HEADER */

	return fh;
}

/************************ DRAW FRAME TO GENERIC BUFFER ********************/

static void DrawFrameToBuffer(
		long x,
		long y,
		long groupNum,
		long shapeNum,
		long frameNum,
		bool mask,
		uint8_t* destBuffer,
		int destBufferWidth,
		int destBufferHeight
		)
{
					/* CALC ADDRESS OF FRAME TO DRAW */

	const uint8_t*	pixelData	= nil;
	const uint8_t*	maskData	= nil;

	const FrameHeader* fh = GetFrameHeader(
			groupNum,
			shapeNum,
			frameNum,
			&pixelData,
			mask? &maskData: nil
	);

	x += fh->x;										// use position offsets
	y += fh->y;

	x += gScreenXOffset;							// global centering offset
	y += gScreenYOffset;

	if (x < 0 || x >= destBufferWidth ||			// see if out of bounds
		y < 0 || y >= destBufferHeight)
		return;

	uint8_t* destPtr = destBuffer + y*destBufferWidth + x;

						/* DO THE DRAW */

	if (!mask)
	{
		for (int row = fh->height; row; row--)
		{
			SDL_memcpy(destPtr, pixelData, fh->width);

			destPtr += destBufferWidth;				// next row
			pixelData += fh->width;
		}
	}
	else
	{
		const uint8_t* srcPtr	= pixelData;
		const uint8_t* maskPtr	= maskData;

		for (int row = fh->height; row; row--)
		{
			uint8_t* destPtr2 = destPtr;			// get line start ptr

			for (int col = fh->width; col; col--)
			{
				*destPtr2 = (*destPtr2 & *maskPtr) | (*srcPtr);
				destPtr2++;
				maskPtr++;
				srcPtr++;
			}

			destPtr += destBufferWidth;			// next row
		}
	}
}

/************************ DRAW FRAME TO SCREEN ********************/
//
// NOTE: draws directly to the screen
//
// INPUT: x/y = LOCAL screen coords, not global!!!
//

void DrawFrameToScreen(long x,long y,long groupNum,long shapeNum,long frameNum)
{
	DrawFrameToBuffer(
			x,
			y,
			groupNum,
			shapeNum,
			frameNum,
			true,
			gIndexedFramebuffer,
			VISIBLE_WIDTH,
			VISIBLE_HEIGHT
	);
}

/************************ DRAW FRAME TO SCREEN: NO MASK  ********************/
//
// NOTE: draws directly to the screen
//
// INPUT: x/y = LOCAL screen coords, not global!!!
//

void DrawFrameToScreen_NoMask(long x,long y,long groupNum,long shapeNum,long frameNum)
{
	DrawFrameToBuffer(
			x,
			y,
			groupNum,
			shapeNum,
			frameNum,
			false,
			gIndexedFramebuffer,
			VISIBLE_WIDTH,
			VISIBLE_HEIGHT
	);
}

/************************ DRAW FRAME TO BACKGROUND BUFFER ********************/

void DrawFrameToBackground(long x,long y,long groupNum,long shapeNum,long frameNum)
{
	DrawFrameToBuffer(
			x,
			y,
			groupNum,
			shapeNum,
			frameNum,
			true,
			(uint8_t*) *gBackgroundHandle,
			OFFSCREEN_WIDTH,
			OFFSCREEN_HEIGHT
	);
}

/************************* ZAP SHAPE TABLE ***************************/
//
// groupNum = $ff means zap all
//

void ZapShapeTable(long groupNum)
{
long	i,i2;

	if (groupNum == 0xff)
	{
		i = 0;
		i2 = MAX_SHAPE_GROUPS-1;
	}
	else
	{
		i = groupNum;
		i2 = groupNum;
	}

	for ( ; i<=i2; i++)
	{
		if (gShapeTableHandle[i] != nil)
		{
			DisposeHandle(gShapeTableHandle[i]);
			gShapeTableHandle[i] = nil;

			// Clear pointers to shapes so the game will segfault if inadvertantly reusing zombie shapes
			SDL_memset(gSHAPE_HEADER_Ptrs[i], 0, sizeof(gSHAPE_HEADER_Ptrs[i]));
		}
	}
}




/************************** CHECK FOOT PRIORITY ****************************/

bool CheckFootPriority(long x, long y, long width)
{
long	col,row;
long	x2;


	if (y < 0 || y >= gPlayfieldHeight || x < 0 || x >= gPlayfieldWidth)		// check for bounds error
		return(false);

	row = y >> TILE_SIZE_SH;
	col = x >> TILE_SIZE_SH;
	x2 = (x+width) >> TILE_SIZE_SH;

	for (; col <= x2; col ++)
	{
		if (gPlayfield[row][col] & TILE_PRIORITY_MASK)
			return(true);
	}
	return(false);
}


/************************ DRAW A SPRITE ********************/
//
// Normal draw routine to draw a sprite Object
//

void DrawASprite(ObjNode *theNodePtr)
{
int32_t	width;
int32_t	height;
int32_t	frameNum;
int32_t	x,y,offset;
Rect	oldBox;
int32_t	shapeNum,groupNum;
uint8_t*		destPtr;
uint8_t*		destStartPtr;
const uint8_t*	maskPtr;
const uint8_t*	srcPtr;

	if (theNodePtr->PFCoordsFlag)					// see if do special PF Draw code
	{
		DrawPFSprite(theNodePtr);
		return;
	}

	groupNum = theNodePtr->SpriteGroupNum;			// get shape group #
	shapeNum = theNodePtr->Type;					// get shape type
	frameNum = theNodePtr->CurrentFrame;			// get frame #
	x = (theNodePtr->X.Int);						// get short x coord
	y = (theNodePtr->Y.Int);						// get short y coord
	x += theNodePtr->ScriptVisualOffsetX / 65536;
	y += theNodePtr->ScriptVisualOffsetY / 65536;

					/* CALC ADDRESS OF FRAME TO DRAW */

	const FrameHeader* fh = GetFrameHeader(
			groupNum,
			shapeNum,
			frameNum,
			&srcPtr,
			&maskPtr
	);

	width = fh->width;								// get width
	height = fh->height;							// get height

	x += fh->x;										// use position offsets
	y += fh->y;

	x += gScreenXOffset;							// global centering offset
	y += gScreenYOffset;

	oldBox = theNodePtr->drawBox;						// remember old box

	if ((x < gRegionClipLeft[theNodePtr->ClipNum]) ||		// see if out of bounds
		((x+width) >= gRegionClipRight[theNodePtr->ClipNum]) ||
		((y+height) <= gRegionClipTop[theNodePtr->ClipNum]) ||
		(y >= gRegionClipBottom[theNodePtr->ClipNum]))
			goto update;

	if	((y+height) > gRegionClipBottom[theNodePtr->ClipNum])	// see if need to clip height
		height -= (y+height)-gRegionClipBottom[theNodePtr->ClipNum];

	if (y < gRegionClipTop[theNodePtr->ClipNum])			// see if need to clip TOP
	{
		offset = gRegionClipTop[theNodePtr->ClipNum]-y;
		y = gRegionClipTop[theNodePtr->ClipNum];
		height -= offset;
		srcPtr += offset*width;
		maskPtr += offset*width;
	}

	if (theNodePtr->UpdateBoxFlag)						// see if using update regions
	{
		theNodePtr->drawBox.left = x;					// set drawn box
		theNodePtr->drawBox.right = x+(width<<2)-1;		// pixel widths
		theNodePtr->drawBox.top = y;
		theNodePtr->drawBox.bottom = y+height;
	}

	destStartPtr = gOffScreenLookUpTable[y] + x;		// calc draw addr

						/* DO THE DRAW */
	if (height <= 0)										// special check for illegal heights
		height = 1;

	do
	{
		destPtr = destStartPtr;								// get line start ptr

		for (int i = width; i; i--)
		{
			*destPtr = (*destPtr & *maskPtr) | (*srcPtr);
			destPtr++;
			srcPtr++;
			maskPtr++;
		}

		destStartPtr += OFFSCREEN_WIDTH;					// next row
	} while(--height);


					/* MAKE AN UPDATE REGION */
update:
	if (theNodePtr->UpdateBoxFlag)							// see if using update regions
	{
		if (oldBox.left > theNodePtr->drawBox.left)			// setup max box
			oldBox.left = theNodePtr->drawBox.left;

		if (oldBox.right < theNodePtr->drawBox.right)
			oldBox.right = theNodePtr->drawBox.right;

		if (oldBox.top > theNodePtr->drawBox.top)
			oldBox.top = theNodePtr->drawBox.top;

		if (oldBox.bottom < theNodePtr->drawBox.bottom)
			oldBox.bottom = theNodePtr->drawBox.bottom;

		AddUpdateRegion(oldBox,theNodePtr->ClipNum);
	}
}


/************************ ERASE A SPRITE ********************/

void EraseASprite(ObjNode *theNodePtr)
{
	if (theNodePtr->PFCoordsFlag)					// see if do special PF Erase code
	{
		ErasePFSprite(theNodePtr);
		return;
	}

	int x = theNodePtr->drawBox.left;				// get x coord
	int y = theNodePtr->drawBox.top;				// get y coord

	if ((x < 0) ||									// see if out of bounds
		(x >= OFFSCREEN_WIDTH) ||
		(y < 0) ||
		(y >= OFFSCREEN_HEIGHT))
			return;

	int width = (((theNodePtr->drawBox.right)-x)>>2)+2;		// in longs
	width <<= 2;											// convert back to bytes

	int height = (theNodePtr->drawBox.bottom)-y;


	uint8_t*		destPtr	= gOffScreenLookUpTable[y]+x;	// calc read/write addrs
	const uint8_t*	srcPtr	= gBackgroundLookUpTable[y]+x;

						/* DO THE ERASE */

	for (; height > 0; height--)
	{
		SDL_memcpy(destPtr, srcPtr, width);

		destPtr	+= OFFSCREEN_WIDTH;		// next row
		srcPtr	+= OFFSCREEN_WIDTH;
	}
}

/************************ DRAW PLAYFIELD SPRITE ********************/
//
// Draws shape obj into Playfield circular buffer
//

static void DrawPFSprite(ObjNode *theNodePtr)
{
long	width,height;
uint8_t*			destStartPtr;
const uint8_t*		tileMaskStartPtr;
const uint8_t*		srcStartPtr;
const uint8_t*		originalSrcStartPtr;
const uint8_t*		maskStartPtr;
const uint8_t*		originalMaskStartPtr;
long	frameNum;
long	realWidth,originalY,topToClip,leftToClip;
long	drawWidth,shapeNum,groupNum,numHSegs;
Boolean	priorityFlag;
int32_t	x, y;

	groupNum = theNodePtr->SpriteGroupNum;				// get shape group #
	shapeNum = theNodePtr->Type;						// get shape type
	frameNum = theNodePtr->CurrentFrame;				// get frame #

					/* GET OBJECT POSITION (INTERPOLATED IN FRAMERATE-INDEPENDENT MODE)  */

	TweenObjectPosition(theNodePtr, &x, &y);
	x += theNodePtr->ScriptVisualOffsetX / 65536;
	y += theNodePtr->ScriptVisualOffsetY / 65536;

					/* CALC ADDRESS OF FRAME TO DRAW */

	const FrameHeader* fh = GetFrameHeader(
			groupNum,
			shapeNum,
			frameNum,
			(const uint8_t**) &srcStartPtr,
			(const uint8_t**) &maskStartPtr
	);

	drawWidth = realWidth = width = fh->width;		// get pixel width
	height = fh->height;							// get height
	x += fh->x;										// use position offsets (still global coords)
	y += fh->y;

				/************************/
				/*  CHECK IF VISIBLE    */
				/************************/

	if (((x+width) < gTweenedScrollX) || ((y+height) < gTweenedScrollY) ||
		(x >= (gTweenedScrollX+PF_BUFFER_WIDTH)) ||
		(y >= (gTweenedScrollY+PF_BUFFER_HEIGHT)))
	{
		theNodePtr->drawBox.left = 0;
		theNodePtr->drawBox.right = 0;
		theNodePtr->drawBox.top = 0;
		theNodePtr->drawBox.bottom = 0;
		return;
	}

					/***********************/
					/* CHECK VIEW CLIPPING */
					/***********************/

	if ((y+height) > (gTweenedScrollY+PF_BUFFER_HEIGHT))		// check vertical view clipping (bottom)
		height -= (y+height)-(gTweenedScrollY+PF_BUFFER_HEIGHT);

	if (y < gTweenedScrollY)									// check more vertical view clipping (top)
	{
		topToClip = (gTweenedScrollY-y);
		y += topToClip;
		height -= topToClip;
	}
	else
		topToClip = 0;

	if ((x+width) > (gTweenedScrollX+PF_BUFFER_WIDTH))			// check horiz view clipping (right)
	{
		width -= (x+width)-(gTweenedScrollX+PF_BUFFER_WIDTH);
		drawWidth = width;
	}

	if (x < gTweenedScrollX)									// check more horiz view clip (left)
	{
		leftToClip = (gTweenedScrollX-x);
		x += leftToClip;
		width -= leftToClip;
		drawWidth = width;
	}
	else
		leftToClip = 0;


	if (theNodePtr->TileMaskFlag)
	{
		// see if use priority masking
		// Source port note: pass in non-extrapolated foot Y to avoid blinking when an object is walking south towards a wall
		priorityFlag = CheckFootPriority(x, theNodePtr->Y.Int, drawWidth);
	}
	else
		priorityFlag = false;

	theNodePtr->drawBox.top = y = originalY =  (y % PF_BUFFER_HEIGHT);	// get PF buffer pixel coords to start @
	theNodePtr->drawBox.left = x = (x % PF_BUFFER_WIDTH);
	theNodePtr->drawBox.right = width;							// right actually = width
	theNodePtr->drawBox.bottom = height;

	if ((x+width) > PF_BUFFER_WIDTH)							// check horiz buffer clipping
	{
		width -= ((x+width)-PF_BUFFER_WIDTH);
		numHSegs = 2;											// 2 horiz segments
	}
	else
		numHSegs = 1;

	leftToClip += (topToClip*realWidth);
	srcStartPtr += leftToClip;
	maskStartPtr += leftToClip;
	originalSrcStartPtr = srcStartPtr;	 						// get ptr to PIXEL_DATA
	originalMaskStartPtr = maskStartPtr; 						// get ptr to MASK_DATA

	destStartPtr = gPFLookUpTable[y] + x;						// calc draw addr

						/* DO THE DRAW */


	if (!priorityFlag)
	{
		for (; numHSegs > 0; numHSegs--)
		{
			for (int drawHeight = 0; drawHeight < height; drawHeight++)
			{
				uint8_t*		destPtr		= destStartPtr;		// get line start ptr
				const uint8_t*	srcPtr		= srcStartPtr;
				const uint8_t*	maskPtr		= maskStartPtr;
				for (int i = width; i; i--)
				{
					*destPtr = (*destPtr & *maskPtr) | *srcPtr;
					destPtr++;
					maskPtr++;
					srcPtr++;
				}

				srcStartPtr += realWidth;						// next sprite line
				maskStartPtr += realWidth;						// next mask line

				if (++y >=  PF_BUFFER_HEIGHT)					// see if wrap buffer vertically
				{
					destStartPtr = gPFLookUpTable[0] + x;		// wrap to top
					y = 0;
				}
				else
					destStartPtr += PF_BUFFER_WIDTH;			// next buffer line
			}

			if (numHSegs == 2)
			{
				destStartPtr = gPFLookUpTable[y = originalY];	// set buff addr for segment #2
				x = 0;
				srcStartPtr = originalSrcStartPtr+width;
				maskStartPtr = originalMaskStartPtr+width;
				width = drawWidth-width;
			}
		}
	}
	else
	{
					/**************************/
					/* DRAW IT WITH TILE MASK */
					/**************************/

		tileMaskStartPtr = gPFMaskLookUpTable[y] + x;			// calc tilemask addr

		for (; numHSegs > 0; numHSegs--)
		{
			for (int drawHeight = 0; drawHeight < height; drawHeight++)
			{
				uint8_t* destPtr			= destStartPtr;		// get line start ptr
				const uint8_t* srcPtr		= srcStartPtr;
				const uint8_t* maskPtr		= maskStartPtr;
				const uint8_t* tileMaskPtr	= tileMaskStartPtr;

				for (int i = width; i; i--)						// draw remaining pixels
				{
					*destPtr =  (*destPtr & (*maskPtr | *tileMaskPtr)) |
								 (*srcPtr & (*tileMaskPtr ^ 0xff));
					destPtr++;
					maskPtr++;
					srcPtr++;
					tileMaskPtr++;
				}

				srcStartPtr += realWidth;						// next sprite line
				maskStartPtr += realWidth;						// next mask line

				if (++y >=  PF_BUFFER_HEIGHT)					// see if wrap buffer vertically
				{
					destStartPtr = gPFLookUpTable[0] + x;	// wrap to top
					tileMaskStartPtr = gPFMaskLookUpTable[0] + x;
					y = 0;
				}
				else
				{
					destStartPtr += PF_BUFFER_WIDTH;			// next buffer line
					tileMaskStartPtr += PF_BUFFER_WIDTH;
				}
			}

			if (numHSegs == 2)
			{
				destStartPtr = gPFLookUpTable[originalY];		// set buff addr for segment #2
				tileMaskStartPtr = gPFMaskLookUpTable[y = originalY];
				x = 0;
				srcStartPtr = originalSrcStartPtr+width;
				maskStartPtr = originalMaskStartPtr+width;
				width = drawWidth-width;
			}
		}
	}
}

/************************ ERASE PLAYFIELD SPRITE ********************/

static void ErasePFSprite(ObjNode *theNodePtr)
{
long	width,height,drawWidth,y;
uint8_t*		destPtr;
const uint8_t*	srcPtr;
long	x;
long	numHSegs;
long	originalY;

	x = theNodePtr->drawBox.left;					// remember area in the drawbox
	drawWidth = width = theNodePtr->drawBox.right;	// right actually = width
	originalY = y = theNodePtr->drawBox.top;
	height = theNodePtr->drawBox.bottom;

	if ((height <= 0) || (width <= 0))							// see if anything there
		return;

	if ((x+width) >= PF_BUFFER_WIDTH)				// check horiz clipping
	{
		width -= ((x+width)-PF_BUFFER_WIDTH);
		numHSegs = 2;								// 2 horiz segments
	}
	else
		numHSegs = 1;


	destPtr = gPFLookUpTable[y] + x;				// calc draw addr
	srcPtr = gPFCopyLookUpTable[y] + x;				// calc source addr

						/* DO THE ERASE */

	for (; numHSegs > 0; numHSegs--)
	{
		for (int drawHeight = 0; drawHeight < height; drawHeight++)
		{
			SDL_memcpy(destPtr, srcPtr, width);		// erase segment

			if (++y >=  PF_BUFFER_HEIGHT)			// see if wrap buffer vertically
			{
				destPtr = gPFLookUpTable[0] + x;	// wrap to top
				srcPtr = gPFCopyLookUpTable[0] + x;
				y = 0;
			}
			else
			{
				destPtr += PF_BUFFER_WIDTH;			// next buffer line
				srcPtr += PF_BUFFER_WIDTH;
			}
		}

		if (numHSegs == 2)
		{
			destPtr = gPFLookUpTable[originalY];	// set buff addr for segment #2
			srcPtr = gPFCopyLookUpTable[originalY];
			y = originalY;
			x = 0;
			width = drawWidth-width;
		}
	}
}
