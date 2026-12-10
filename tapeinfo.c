/* Copyright 2000 Enhanced Software Technologies Inc.
 * Copyright 2007-2008 by Robert Nelson <robertn@the-nelsons.org>
 * Copyright 2026 Red Hat
 *   Released under terms of the GNU General Public License as
 * required by the license on 'mtxl.c'.
 * $Date: 2008-08-19 03:03:38 -0700 (Tue, 19 Aug 2008) $
 * $Revision: 193 $
 */

/*#define DEBUG_PARTITION */
/*#define DEBUG 1 */

/* What this does: This basically dumps out the contents of the following
 * pages:
 *
 * Inquiry -- prints full inquiry info. If it's not a tape drive, this is
 * the end of things.
 *    DeviceType:
 *    Manufacturer:
 *    ProdID:  
 *    ProdRevision:
 *
 * Log Sense: TapeAlert Page (if supported):
 *    TapeAlert:[message#]<Message>  e.g. "TapeAlert:[22]Cleaning Cartridge Worn Out"
 *  
 * Mode Sense: 
 *  Data Compression Page:
 *    DataCompEnabled:<yes|no>
 *    DataCompCapable:<yes|no>
 *    DataDeCompEnabled:<yes|no>
 *    CompType:<number>
 *    DeCompType:<number>
 *
 *  Device Configuration Page:
 *    ActivePartition:<#>
 *    DevConfigComp:<#>    -- the compression byte in device config page.
 *    EarlyWarningSize:<#> -- size of early warning buffer?
 *
 *  Medium Partition Page:
 *    NumPartitions:<#>
 *    MaxPartitions:<#>
 *    Partition[0]:<size>
 *    Partition[1]:<size>...
 *
 * Read Block Limits command:
 *    MinBlock:<#>  -- Minimum block size.
 *    MaxBlock:<#>  -- Maximum block size. 
 *
 * Read Attribute: Medium Auxiliary Memory (if the cartridge has it),
 * always printed last:
 *    CartridgeLoadCount:<#>
 *    CartridgeSerialNumber:'<string>'
 *    Cartridge<name>:<value> -- one line per attribute, see MAMAttributes[].
 *    CartridgeAttribute[0x<id>]:<value> -- attributes we have no name for.
 */

#include <stdio.h>
#include <string.h>
#include "mtx.h"
#include "mtxl.h"

char	*argv0;

/* INQUIRY vendor, without trailing spaces. */
static char InquiryVendor[9];

void usage(void)
{
	FatalError("Usage: tapeinfo -f <generic-device>\n");
}

/* A table for printing out the peripheral device type as ASCII. */ 
static char *PeripheralDeviceType[32] =
{
	"Disk Drive",
	"Tape Drive",
	"Printer",
	"Processor",
	"Write-once",
	"CD-ROM",
	"Scanner",
	"Optical",
	"Medium Changer",
	"Communications",
	"ASC IT8",
	"ASC IT8",
	"RAID Array",
	"Enclosure Services",
	"OCR/W",
	"Bridging Expander",	/* 0x10 */
	"Reserved",				/* 0x11 */
	"Reserved",				/* 0x12 */
	"Reserved",				/* 0x13 */
	"Reserved",				/* 0x14 */
	"Reserved",				/* 0x15 */
	"Reserved",				/* 0x16 */
	"Reserved",				/* 0x17 */
	"Reserved",				/* 0x18 */
	"Reserved",				/* 0x19 */
	"Reserved",				/* 0x1a */
	"Reserved",				/* 0x1b */
	"Reserved",				/* 0x1c */
	"Reserved",				/* 0x1d */
	"Reserved",				/* 0x1e */
	"Unknown"				/* 0x1f */
};



/* Response codes of fixed format sense data, the only format that
 * RequestSense_T describes.
 */
#define SENSE_CURRENT	0x70
#define SENSE_DEFERRED	0x71

/* we call it MediumChangerFD for history reasons, sigh. */

/* now to print inquiry information: Copied from other one.... */

static void ReportInquiry(DEVICE_TYPE MediumChangerFD)
{
	RequestSense_T RequestSense;
	Inquiry_T *Inquiry;
	int i;

	Inquiry = RequestInquiry(MediumChangerFD, &RequestSense);
	if (Inquiry == NULL)
	{
		PrintRequestSense(&RequestSense);
		FatalError("INQUIRY Command Failed\n");
	}

	printf("Product Type: %s\n", PeripheralDeviceType[Inquiry->PeripheralDeviceType]);

	printf("Vendor ID: '");
	for (i = 0; i < sizeof(Inquiry->VendorIdentification); i++)
		printf("%c", Inquiry->VendorIdentification[i]);

	memcpy(InquiryVendor, Inquiry->VendorIdentification, sizeof(Inquiry->VendorIdentification));
	for (i = sizeof(Inquiry->VendorIdentification); i > 0 && InquiryVendor[i - 1] == ' '; i--)
		InquiryVendor[i - 1] = '\0';

	printf("'\nProduct ID: '");
	for (i = 0; i < sizeof(Inquiry->ProductIdentification); i++)
		printf("%c", Inquiry->ProductIdentification[i]);

	printf("'\nRevision: '");
	for (i = 0; i < sizeof(Inquiry->ProductRevisionLevel); i++)
		printf("%c", Inquiry->ProductRevisionLevel[i]);
	printf("'\n");

	if (Inquiry->MChngr)
	{
		/* check the attached-media-changer bit... */
		printf("Attached Changer API: Yes\n");
	}
	else
	{
		printf("Attached Changer API: No\n");
	}

	free(Inquiry);		/* well, we're about to exit, but ... */
}




/* Okay, now for the Log Sense Tape Alert Page (if supported): */
#define TAPEALERT_SIZE 2048  /* max size of tapealert buffer. */ 
#define MAX_TAPE_ALERT 0x41

static char *tapealert_messages[] =
{
	"Undefined", /* 0 */
	"         Read: Having problems reading (slowing down)", /* 1 */
	"        Write: Having problems writing (losing capacity)", /* 2 */
	"   Hard Error: Uncorrectable read/write error", /* 3 */
	"        Media: Media Performance Degraded, Data Is At Risk", /* 4 */
	" Read Failure: Tape faulty or tape drive broken", /* 5 */
	"Write Failure: Tape faulty or tape drive broken", /* 6 */
	"   Media Life: The tape has reached the end of its useful life", /* 7 */
	"Not Data Grade:Replace cartridge with one  containing data grade tape",/*8*/
	"Write Protect: Attempted to write to a write-protected cartridge",/*9 */
	"   No Removal: Cannot unload, initiator is preventing media removal", /*a*/
	"Cleaning Media:Cannot back up or restore to a cleaning cartridge", /* b */
	"   Bad Format: The loaded tape contains data in an unsupported format", /*c */
	" Snapped Tape: The data cartridge contains a broken tape", /* d */
	"Undefined", /* e */
	"Undefined", /* f */
	"Undefined", /* 10 */
	"Undefined", /* 11 */
	"Undefined", /* 12 */
	"Undefined", /* 13 */
	"    Clean Now: The tape drive neads cleaning NOW", /* 0x14 */
	"Clean Periodic:The tape drive needs to be cleaned at next opportunity", /* 0x15 */
	"Cleaning Media:Cannot clean because cleaning cartridge used up, insert new cleaning cartridge to clean the drive", /* 0x16 */
	"Undefined", /* 0x17 */
	"Undefined", /* 0x18 */
	"Undefined", /* 0x19 */
	"Undefined", /* 0x1a */
	"Undefined", /* 0x1b */
	"Undefined", /* 0x1c */
	"Undefined", /* 0x1d */
	"   Hardware A: Tape drive has a problem not read/write related", /* 0x1e */
	"   Hardware B: Tape drive has a problem not read/write related", /* 0x1f */
	"    Interface: Problem with SCSI interface between tape drive and initiator", /* 0x20 */
	"  Eject Media: The current operation has failed. Eject and reload media", /* 0x21 */
	"Download Fail: Attempt to download new firmware failed", /* 0x22 */
	"Undefined", /* 0x23 */
	"Undefined", /* 0x24 */
	"Undefined", /* 0x25 */
	"Undefined", /* 0x26 */
	"Undefined", /* 0x27 */
	"Loader Hardware A: Changer having problems communicating with tape drive", /* 0x28   40 */
	"Loader Stray Tape: Stray tape left in drive from prior error", /* 0x29 41 */
	"Loader Hardware B: Autoloader mechanism has a fault", /* 0x2a 42 */
	"  Loader Door: Loader door is open, please close it", /* 0x2b 43 */
	"Undefined", /* 0x2c */
	"Undefined", /* 0x2d */
	"Undefined", /* 0x2e */
	"Undefined", /* 0x2f */
	"Undefined", /* 0x30 */
	"Undefined", /* 0x31 */
	"Undefined", /* 0x32 */
	"Undefined", /* 0x33 */
	"Undefined", /* 0x34 */
	"Undefined", /* 0x35 */
	"Undefined", /* 0x36 */
	"Undefined", /* 0x37 */
	"Undefined", /* 0x38 */
	"Undefined", /* 0x39 */
	"Undefined", /* 0x3a */
	"Undefined", /* 0x3b */
	"Undefined", /* 0x3c */
	"Undefined", /* 0x3d */
	"Undefined", /* 0x3e */
	"Undefined", /* 0x3f */
	"Undefined" /* 0x40 */
};

typedef struct TapeCapacityStruct
{
	unsigned int partition0_remaining;
	unsigned int partition1_remaining;
	unsigned int partition0_size;
	unsigned int partition1_size;
}	TapeCapacity;

#if defined(DEBUG)
/* DEBUG */
static void dump_data(unsigned char *data, int len)
{
	if (len != 0)
	{
		fprintf(stderr,"DATA:");
		PrintHex(1, data, len);
	}
	else
	{
		fprintf(stderr, "**NO DATA**\n");
	}
}
#endif


/* Request the tape capacity page defined by some DAT autoloaders. */

static TapeCapacity *RequestTapeCapacity(DEVICE_TYPE fd, RequestSense_T *sense)
{
	CDB_T CDB;
	TapeCapacity *result;
	int result_len;

	unsigned char buffer[TAPEALERT_SIZE]; /* Overkill, but ... */

	slow_bzero((char *)buffer,TAPEALERT_SIZE); /*zero it... */

	/* now to create the CDB block: */
	CDB[0] = 0x4d;   /* Log Sense */
	CDB[1] = 0;   
	CDB[2] = 0x31;   /* Tape Capacity Page. */
	CDB[3] = 0;
	CDB[4] = 0;
	CDB[5] = 0;
	CDB[6] = 0;
	CDB[7] = TAPEALERT_SIZE >> 8 & 0xff;	/* hi byte, allocation size */
	CDB[8] = TAPEALERT_SIZE & 0xff;			/* lo byte, allocation size */
	CDB[9] = 0;								/* reserved */ 

	if (SCSI_ExecuteCommand(fd, Input, &CDB, 10, buffer, TAPEALERT_SIZE, sense) != 0)
	{
		/*    fprintf(stderr,"RequestTapeCapacity: Command failed: Log Sense\n"); */
		return NULL;
	}

	/* dump_data(buffer,64); */

	/* okay, we have stuff in the result buffer: the first 4 bytes are a header:
	* byte 0 should be 0x31, byte 1 == 0, bytes 2,3 tell how long the
	* log page is. 
	*/
	if ((buffer[0]&0x3f) != 0x31)
	{
		/*    fprintf(stderr,"RequestTapeCapacity: Invalid header for page (not 0x31).\n"); */
		return NULL;
	}

	result_len = ((int)buffer[2] << 8) + buffer[3];

	if (result_len != 32)
	{
		/*   fprintf(stderr,"RequestTapeCapacity: Page was %d bytes long, not 32 bytes\n",result_len); */
		return NULL; /* This Is Not The Page You're Looking For */
	}

	result = xmalloc(sizeof(TapeCapacity));

	/* okay, now allocate data and move the buffer over there: */

		/*	0  1  2  3  4  5  6  7  8  9
	DATA:	31 00 00 20 00 01 4c 04 01 3a
			10 11 12 13 14 15 16 17 18 19
	DATA:	81 0c 00 02 4c 04 00 00 00 00
			20 21 22 23 24 25 26 27 28 29
	DATA:	00 03 4c 04 01 3f 4b 1f 00 04
			30 31 32 33 34 35
	DATA:	4c 04 00 00 00 00 00 00 00 00
	DATA:	00 00 00 00 00 00 00 00 00 00
	DATA:	00 00 00 00 00 00 00 00 00 00
	DATA:	00 00 00 00
	*/

	result->partition0_remaining =
		((unsigned int)buffer[8]  << 24) +
		((unsigned int)buffer[9]  << 16) +
		((unsigned int)buffer[10] <<  8) + 
		buffer[11];

	result->partition1_remaining =
		((unsigned int)buffer[16] << 24) +
		((unsigned int)buffer[17] << 16) +
		((unsigned int)buffer[18] <<  8) +
		buffer[19];

	result->partition0_size =
		((unsigned int)buffer[24] << 24) +
		((unsigned int)buffer[25] << 16) +
		((unsigned int)buffer[26] <<  8) +
		buffer[27];

	result->partition1_size =
		((unsigned int)buffer[32] << 24) +
		((unsigned int)buffer[33] << 16) +
		((unsigned int)buffer[34] <<  8) +
		buffer[35]; 

	return result;
}



struct tapealert_struct
{
	int length;
	unsigned char *data;
};

static struct tapealert_struct *RequestTapeAlert(DEVICE_TYPE fd, RequestSense_T *sense)
{
	CDB_T CDB;

	struct tapealert_struct *result;
	int i, tapealert_len, result_idx;

	unsigned char buffer[TAPEALERT_SIZE];
	unsigned char *walkptr;

	slow_bzero((char *)buffer, TAPEALERT_SIZE); /*zero it... */

	/* now to create the CDB block: */
	CDB[0] = 0x4d;	/* Log Sense */
	CDB[1] = 0;
	CDB[2] = 0x2e;	/* Tape Alert Page. */
	CDB[3] = 0;
	CDB[4] = 0;
	CDB[5] = 0;
	CDB[6] = 0;
	CDB[7] = TAPEALERT_SIZE >> 8 & 0xff;	/* hi byte, allocation size */
	CDB[8] = TAPEALERT_SIZE & 0xff;			/* lo byte, allocation size */
	CDB[9] = 0;								/* reserved */

	if (SCSI_ExecuteCommand(fd,Input,&CDB,10,buffer,TAPEALERT_SIZE,sense)!=0)
	{
		return NULL;
	}

	result = xmalloc(sizeof(struct tapealert_struct));

	/* okay, we have stuff in the result buffer: the first 4 bytes are a header:
	 * byte 0 should be 0x2e, byte 1 == 0, bytes 2,3 tell how long the
	 * tapealert page is. 
	 */
	if ((buffer[0]&0x3f) != 0x2e)
	{
		result->data = NULL;
		result->length = 0;
		return result;
	}

	tapealert_len = ((int)buffer[2] << 8) + buffer[3];

	if (!tapealert_len)
	{
		result->length = 0;
		result->data = NULL;
		return result;
	}

	/* Clamp to actual buffer data area — device may report total
	 * available data exceeding our allocation length. */
	if (tapealert_len > TAPEALERT_SIZE - 4)
		tapealert_len = TAPEALERT_SIZE - 4;

	/* okay, now allocate data and move the buffer over there: */
	result->length = MAX_TAPE_ALERT;
	result->data = xzmalloc(MAX_TAPE_ALERT); /* alloc & zero. */

	walkptr = &buffer[4];
	i = 0;

	while (i < tapealert_len)
	{
		int remaining;
		int param_len;

		remaining = tapealert_len - i;
		if (remaining < 4)
			break;

		param_len = walkptr[3];
		if (param_len < 1 || (4 + param_len) > remaining)
			break;

		result_idx=(((int)walkptr[0])<<8) + walkptr[1]; /* the parameter #. */
		if (result_idx > 0 && result_idx < MAX_TAPE_ALERT)
		{
			if (walkptr[4])
			{
				result->data[result_idx] = 1;
			}
			else
			{
				result->data[result_idx] = 0;
			}
#ifdef DEBUGOLD1
			fprintf(stderr,"Alert[0x%x]=%d\n",result_idx,result->data[result_idx]);
			fflush(stderr);
#endif
		}
		else
		{
			FatalError("Invalid tapealert page: %d\n",result_idx);
		}

		i = i + 4 + param_len;
		walkptr = walkptr + 4 + param_len;
	}
	return result;
}

static void ReportTapeCapacity(DEVICE_TYPE fd)
{
	/* we actually ignore a bad sense reading, like might happen if the 
	 * tape drive does not support the tape capacity page. 
	 */

	RequestSense_T RequestSense;

	TapeCapacity *result;

	result=RequestTapeCapacity(fd,&RequestSense);

	if (!result)
		return;

	printf("Partition 0 Remaining Kbytes: %d\n", result->partition0_remaining);
	printf("Partition 0 Size in Kbytes: %d\n", result->partition0_size);

	if (result->partition1_size)
	{
		printf("Partition 1 Remaining Kbytes: %d\n", result->partition1_remaining);
		printf("Partition 1 Size in Kbytes: %d\n", result->partition1_size);
	}

	free(result);
}



static void ReportTapeAlert(DEVICE_TYPE fd)
{
	/* we actually ignore a bad sense reading, like might happen if the 
	 * tape drive does not support the tapealert page. 
	 */

	RequestSense_T RequestSense;

	struct tapealert_struct *result;
	int i;

	result=RequestTapeAlert(fd,&RequestSense);

	if (!result)
		return; /* sorry. Don't print sense here. */

	if (!result->length)
		return; /* sorry, no alerts valid. */

	for (i = 0; i < result->length; i++)
	{
		if (result->data[i])
		{
			printf("TapeAlert[%d]: %s.\n", i, tapealert_messages[i]);
		}
	}

	free(result->data);
	free(result);
}

static unsigned char
*mode_sense(DEVICE_TYPE fd, char pagenum, int alloc_len,  RequestSense_T *RequestSense)
{
	CDB_T CDB;

	unsigned char *input_buffer;
	unsigned char *tmp;
	unsigned char *retval;
	int i, pagelen;

	if (alloc_len > 255)
	{
		FatalError("mode_sense(6) can only read up to 255 characters!\n");
	}

	input_buffer = (unsigned char *)xzmalloc(256); /* overdo it, eh? */

	/* clear the sense buffer: */
	slow_bzero((char *)RequestSense, sizeof(RequestSense_T));

	/* returns an array of bytes in the page, or, if not possible, NULL. */
	CDB[0] = 0x1a; /* Mode Sense(6) */
	CDB[1] = 0; 
	CDB[2] = pagenum; /* the page to read. */
	CDB[3] = 0;
	CDB[4] = 255; /* allocation length. This does max of 256 bytes! */
	CDB[5] = 0;

	if (SCSI_ExecuteCommand(fd, Input, &CDB, 6, input_buffer, 255, RequestSense) != 0)
	{
#ifdef DEBUG_MODE_SENSE
		fprintf(stderr,"Could not execute mode sense...\n");
		fflush(stderr);
#endif
		return NULL; /* sorry, couldn't do it. */
	}

	/* Oh hell, write protect is the only thing I have: always print
	 * it if our mode page was 0x0fh, before skipping past buffer: 
	 * if the media is *NOT* write protected, just skip, sigh. 
	 *
	 * Oh poops, the blocksize is reported in the block descriptor header
	 * <   * too. Again, just print if our mode page was 0x0f...
	 */
	if (pagenum == 0x0f)
	{
		int blocklen;

		if (input_buffer[2] & 0x80)
		{
			printf("WriteProtect: yes\n");
		}

		if (input_buffer[2] & 0x70)
		{
			printf("BufferedMode: yes\n");
		}

		if (input_buffer[1] )
		{
			printf("Medium Type: 0x%x\n", input_buffer[1]);
		}
		else
		{
			printf("Medium Type: Not Loaded\n");
		}

		printf("Density Code: 0x%x\n", input_buffer[4]);
		/* Put out the block size: */

		blocklen =	((int)input_buffer[9]  << 16)+
					((int)input_buffer[10] <<  8)+
					input_buffer[11];

		printf("BlockSize: %d\n", blocklen);
	}

	/* First skip past any header.... */
	if (4 + input_buffer[3] >= 255)
	{
		free(input_buffer);
		return NULL;
	}

	tmp = input_buffer + 4 + input_buffer[3];

	/* now find out real length of page... */
	pagelen = tmp[1] + 2;
	if (pagelen > 255 - 4 - input_buffer[3])
		pagelen = 255 - 4 - input_buffer[3];
	if (pagelen < 2)
	{
		free(input_buffer);
		return NULL;
	}

	retval = xmalloc(pagelen);

	/* and copy our data to the new page. */
	for (i=0;i<pagelen;i++)
	{
		retval[i]=tmp[i];
	}

	/* Callers check the page length field (page[1]) before reading; make it
	 * agree with the (possibly clamped) number of bytes actually returned.
	 */
	retval[1] = (unsigned char)(pagelen - 2);

	/* okay, free our input buffer: */
	free(input_buffer);
	return retval;
}


#define DCE_MASK 0x80
#define DCC_MASK 0x40
#define DDE_MASK 0x80

static void ReportCompressionPage(DEVICE_TYPE fd)
{
	/* actually ignore a bad sense reading, like might happen if the tape
	* drive does not support the mode sense compression page. 
	*/

	RequestSense_T RequestSense;

	unsigned char *compression_page;

	compression_page=mode_sense(fd,0x0f,16,&RequestSense);

	if (!compression_page)
	{
		return;  /* sorry! */
	}

	if (compression_page[1] + 2 < 12)
	{
		free(compression_page);
		return;
	}

	/* Okay, we now have the compression page. Now print stuff from it: */
	printf("DataCompEnabled: %s\n", (compression_page[2] & DCE_MASK)? "yes" : "no");
	printf("DataCompCapable: %s\n", (compression_page[2] & DCC_MASK)? "yes" : "no");
	printf("DataDeCompEnabled: %s\n", (compression_page[3] & DDE_MASK)? "yes" : "no");
	printf("CompType: 0x%x\n",
		(compression_page[4] << 24) +
		(compression_page[5] << 16) +
		(compression_page[6] <<  8) +
		 compression_page[7]);

	printf("DeCompType: 0x%x\n",
		(compression_page[8]  << 24) +
		(compression_page[9]  << 16) +
		(compression_page[10] <<  8) +
		 compression_page[11]);

	free(compression_page);
}

/* Now for the device configuration mode page: */

static void ReportConfigPage(DEVICE_TYPE fd)
{
	RequestSense_T RequestSense;
	unsigned char *config_page;

	config_page = mode_sense(fd, 0x10, 16, &RequestSense);
	if (!config_page)
		return;

	if (config_page[1] + 2 < 14)
	{
		free(config_page);
		return;
	}

	/* Now to print the stuff: */
	printf("ActivePartition: %d\n", config_page[3]);

	/* The following does NOT work accurately on any tape drive I know of... */
	/*  printf("DevConfigComp: %s\n", config_page[14] ? "yes" : "no"); */
	printf("EarlyWarningSize: %d\n",
		(config_page[11] << 16) +
		(config_page[12] <<  8) +
		 config_page[13]);
}

/* ***************************************
 * Medium Partition Page:
 * 
 * The problem here, as we oh so graphically demonstrated during debugging
 * of the Linux 'st' driver :-), is that there are actually *TWO* formats for
 * the Medium Partition Page: There is the "long" format, where there is a
 * partition size word for each partition on the page, and there is a "short"
 * format, beloved of DAT drives, which only has a partition size word for
 * partition #1 (and no partition size word for partition #0, and no
 * provisions for any more partitions). So we must look at the size and
 * # of partitions defined to know what to report as what. 
 *
 ********************************************/

static void ReportPartitionPage(DEVICE_TYPE fd)
{
	RequestSense_T RequestSense;
	unsigned char *partition_page;

	int num_parts,max_parts;
	int i;

	partition_page=mode_sense(fd,0x11,255,&RequestSense);
	if (!partition_page)
		return;

	{
		int pagelen = partition_page[1] + 2;

		if (pagelen < 4)
		{
			free(partition_page);
			return;
		}

		/* Okay, now we have either old format or new format: */
		num_parts = partition_page[3];
		max_parts = partition_page[2];

		printf("NumPartitions: %d\n", num_parts);
		printf("MaxPartitions: %d\n", max_parts);

		if (!num_parts)
		{
			/* if no additional partitions, then ... */
			free(partition_page);
			return;
		}

		/* we know we have at least one partition if we got here. Check the
		 * page size field. If it is 8 or below, then we are the old format....
		 */

#ifdef DEBUG_PARTITION
		fprintf(stderr,"partition_page[1]=%d\n",partition_page[1]);
		fflush(stderr);
#endif
		if (partition_page[1]==8)
		{
			/* old-style! */
			if (pagelen >= 10)
				printf("Partition1: %d\n",(partition_page[8]<<8)+partition_page[9]);
		}
		else
		{
			/* new-style! */
			for (i=0;i<=max_parts;i++)
			{
				if (9 + i * 2 >= pagelen)
					break;
#ifdef DEBUG_PARTITION
				fprintf(stderr,"partition%d:[%d]%d [%d]%d\n", i, 8 + i * 2,
				partition_page[8+i*2]<<8, 9+i*2,partition_page[9 + i * 2]);
				fflush(stderr);
#endif
				printf("Partition%d: %d\n", i,
						(partition_page[8 + i * 2] << 8) + partition_page[9 + i * 2]);
			}
		}
	}
	free(partition_page);
}

/* Medium Auxiliary Memory (MAM), the memory chip in the cartridge. This is
 * read with READ ATTRIBUTE (8Ch) which returns a list of attributes, each
 * with a 5 byte header (identifier, read only bit, format, length) followed
 * by its value.
 *
 * We first ask for the list of attributes the cartridge has (ATTRIBUTE
 * LIST) and then for their values (ATTRIBUTE VALUES) starting at the first
 * one listed. Starting at 0000h does not work on every cartridge: on a
 * never-written LTO-3 tape the list starts at 0003h, and asking for a
 * missing attribute is rejected with ILLEGAL REQUEST.
 *
 * The list is also used to check the values: 
 * At least with a Quantum LTO-3 it's seen to put stray bytes between
 * attributes, after which the attribute lengths no longer lead to the next
 * attribute. When that happens we keep what we have and ask again starting at
 * the next attribute we have not printed yet.
 */

#define MAM_BUFFER_SIZE			8192	/* first try, plenty for LTO-1 to LTO-10 */
#define MAM_MAX_BUFFER_SIZE		65536	/* never ask for more than this */

#define MAM_ATTRIBUTE_VALUES		0x00	/* READ ATTRIBUTE service actions */
#define MAM_ATTRIBUTE_LIST		0x01

#define MAM_FORMAT_ASCII		0x01	/* FORMAT field of an attribute */
#define MAM_FORMAT_TEXT			0x02

/* How to print an attribute's value. */
#define MAM_HEX				0	/* hex digits */
#define MAM_DEC				1	/* unsigned big endian number */
#define MAM_STRING			2	/* ASCII or TEXT */
#define MAM_DENSITY			3	/* density code, in hex */
#define MAM_VENDOR_SERIAL		4	/* 8 byte vendor, 32 byte serial number */
#define MAM_BLOCK			5	/* logical block, all ones = none */
#define MAM_USAGE			6	/* medium or partition usage history */
#define MAM_MEDIUM_TYPE			7	/* data, cleaning or WORM */
#define MAM_WIDTH			8	/* tenths of a millimetre */

struct mam_attribute
{
	int id;
	char *vendor;	/* NULL if standard, else only for this INQUIRY vendor */
	int type;
	char *name;
};

static struct mam_attribute MAMAttributes[] =
{
	/* Device type attributes, kept up to date by the drive. */
	{ 0x0000, NULL, MAM_DEC, "CartridgeRemainingCapacityMiB" },
	{ 0x0001, NULL, MAM_DEC, "CartridgeMaximumCapacityMiB" },
	{ 0x0002, NULL, MAM_HEX, "CartridgeTapeAlertFlags" },
	{ 0x0003, NULL, MAM_DEC, "CartridgeLoadCount" },
	{ 0x0004, NULL, MAM_DEC, "CartridgeMemoryRemaining" },
	{ 0x0005, NULL, MAM_STRING, "CartridgeFormattedAssigningOrganization" },
	{ 0x0006, NULL, MAM_DENSITY, "CartridgeFormattedDensityCode" },
	{ 0x0007, NULL, MAM_DEC, "CartridgeInitializationCount" },
	{ 0x0008, NULL, MAM_STRING, "CartridgeVolumeIdentifier" },
	{ 0x0009, NULL, MAM_DEC, "CartridgeVolumeChangeReference" },
	{ 0x020A, NULL, MAM_VENDOR_SERIAL, "CartridgeDeviceAtLastLoad" },
	{ 0x020B, NULL, MAM_VENDOR_SERIAL, "CartridgeDeviceAtLoad-1" },
	{ 0x020C, NULL, MAM_VENDOR_SERIAL, "CartridgeDeviceAtLoad-2" },
	{ 0x020D, NULL, MAM_VENDOR_SERIAL, "CartridgeDeviceAtLoad-3" },
	{ 0x0220, NULL, MAM_DEC, "CartridgeTotalWrittenMiB" },
	{ 0x0221, NULL, MAM_DEC, "CartridgeTotalReadMiB" },
	{ 0x0222, NULL, MAM_DEC, "CartridgeLoadWrittenMiB" },
	{ 0x0223, NULL, MAM_DEC, "CartridgeLoadReadMiB" },
	{ 0x0224, NULL, MAM_BLOCK, "CartridgeFirstEncryptedBlock" },
	{ 0x0225, NULL, MAM_BLOCK, "CartridgeFirstUnencryptedBlock" },
	{ 0x0340, NULL, MAM_USAGE, "CartridgeUsage" },
	{ 0x0341, NULL, MAM_USAGE, "CartridgePartitionUsage" },

	/* Medium type attributes, written when the cartridge is made. */
	{ 0x0400, NULL, MAM_STRING, "CartridgeManufacturer" },
	{ 0x0401, NULL, MAM_STRING, "CartridgeSerialNumber" },
	{ 0x0402, NULL, MAM_DEC, "CartridgeLengthMeters" },
	{ 0x0403, NULL, MAM_WIDTH, "CartridgeWidthMM" },
	{ 0x0404, NULL, MAM_STRING, "CartridgeAssigningOrganization" },
	{ 0x0405, NULL, MAM_DENSITY, "CartridgeDensityCode" },
	{ 0x0406, NULL, MAM_STRING, "CartridgeManufactureDate" },
	{ 0x0407, NULL, MAM_DEC, "CartridgeMemoryCapacity" },
	{ 0x0408, NULL, MAM_MEDIUM_TYPE, "CartridgeType" },
	{ 0x0409, NULL, MAM_DEC, "CartridgeTypeInformation" },
	{ 0x040A, NULL, MAM_HEX, "CartridgeNumericSerialNumber" },
	{ 0x0500, NULL, MAM_HEX, "CartridgeSupportedDensityCodes" },

	/* Host type attributes, written by backup applications. */
	{ 0x0800, NULL, MAM_STRING, "CartridgeApplicationVendor" },
	{ 0x0801, NULL, MAM_STRING, "CartridgeApplicationName" },
	{ 0x0802, NULL, MAM_STRING, "CartridgeApplicationVersion" },
	{ 0x0803, NULL, MAM_STRING, "CartridgeUserTextLabel" },
	{ 0x0804, NULL, MAM_STRING, "CartridgeDateTimeLastWritten" },
	{ 0x0805, NULL, MAM_DEC, "CartridgeTextLocalizationIdentifier" },
	{ 0x0806, NULL, MAM_STRING, "CartridgeBarcode" },
	{ 0x0807, NULL, MAM_STRING, "CartridgeOwningHostTextualName" },
	{ 0x0808, NULL, MAM_STRING, "CartridgeMediaPool" },
	{ 0x0809, NULL, MAM_STRING, "CartridgePartitionUserTextLabel" },
	{ 0x080A, NULL, MAM_DEC, "CartridgeLoadUnloadAtPartition" },
	{ 0x080B, NULL, MAM_STRING, "CartridgeApplicationFormatVersion" },
	{ 0x080C, NULL, MAM_HEX, "CartridgeVolumeCoherencyInformation" },
	{ 0x0820, NULL, MAM_HEX, "CartridgeGUID" },
	{ 0x0821, NULL, MAM_HEX, "CartridgeMediaPoolGUID" },

	/* Vendor specific attributes. */
	{ 0x0C00, "IBM", MAM_DEC, "CartridgeEODValidity" },
	{ 0x1000, "IBM", MAM_HEX, "CartridgeUniqueIdentity" },
	{ 0x1000, "QUANTUM", MAM_HEX, "CartridgeUniqueIdentity" },
	{ 0x1001, "IBM", MAM_HEX, "CartridgeAltUniqueIdentity" },
	{ 0x1002, "IBM", MAM_HEX, "CartridgeUserDefinedIdentity" },
	{ 0x1010, "IBM", MAM_DEC, "CartridgeOptimizationNeeded" },
	{ 0x1011, "IBM", MAM_DEC, "CartridgeOptimizationVersion" },
	{ 0x1100, "IBM", MAM_DEC, "CartridgeTotalTapeMotionMeters" },

	{ -1, NULL, 0, NULL }
};

/* The counters in the MEDIUM USAGE HISTORY (0340h, 6 bytes each) and
 * PARTITION USAGE HISTORY (0341h, 4 bytes each) attributes.
 */
#define MAM_USAGE_FIELDS	15

static char *MAMUsageFields[MAM_USAGE_FIELDS] =
{
	"CurrentWrittenMiB",
	"CurrentWriteRetries",
	"CurrentReadMiB",
	"CurrentReadRetries",
	"PreviousWrittenMiB",
	"PreviousWriteRetries",
	"PreviousReadMiB",
	"PreviousReadRetries",
	"TotalWrittenMiB",
	"TotalWriteRetries",
	"TotalReadMiB",
	"TotalReadRetries",
	"LoadCount",
	"ChangePartitionCount",
	"PartitionInitializeCount"
};

/* The attribute identifiers from ATTRIBUTE LIST and count of which we
 * have printed.
 */
struct mam_list
{
	int count;
	int *id;
	char *printed;
};

static struct mam_attribute *LookupMAMAttribute(int id)
{
	struct mam_attribute *attr;

	for (attr = MAMAttributes; attr->id >= 0; attr++)
	{
		if (attr->id == id &&
			(attr->vendor == NULL || strcmp(attr->vendor, InquiryVendor) == 0))
		{
			return attr;
		}
	}
	return NULL;
}

/* Print an unsigned big endian number of up to 8 bytes in decimal. This is
 * so we do not need a 64 bit type or a printf(), older MinGW support is 
 * kept.
 */
static void PrintMAMNumber(unsigned char *value, int length)
{
	unsigned char number[8];
	char digits[21];		/* 2^64 - 1 has 20 digits */
	int i, pos, remainder, more;

	memcpy(number, value, length);
	pos = sizeof(digits) - 1;
	digits[pos] = '\0';

	do
	{
		remainder = 0;
		more = 0;
		for (i = 0; i < length; i++)
		{
			remainder = (remainder << 8) + number[i];
			number[i] = remainder / 10;
			remainder = remainder % 10;
			if (number[i] != 0)
				more = 1;
		}
		digits[--pos] = '0' + remainder;
	}
	while (more);

	printf("%s", &digits[pos]);
}

/* Is every byte 0xff, apart from the last which is 'last' */
static int MAMAllOnes(unsigned char *value, int length, int last)
{
	int i;

	for (i = 0; i < length - 1; i++)
	{
		if (value[i] != 0xff)
			return 0;
	}
	return value[length - 1] == last;
}

static void PrintMAMHex(unsigned char *value, int length)
{
	int i;

	if (length > 0)
		printf("0x");

	for (i = 0; i < length; i++)
		printf("%02x", value[i]);
}

/* ASCII and TEXT values are padded with spaces, but spec allows padding
 * with NULs, so string ends at the first NUL and trailing spaces are
 * dropped.
 */
static int MAMStringLength(unsigned char *value, int length)
{
	int end;

	for (end = 0; end < length && value[end] != 0; end++)
		;

	while (end > 0 && value[end - 1] == ' ')
		end--;

	return end;
}

/* Print a string without quotes, anything not printable ASCII as '?'. */
static void PrintMAMString(unsigned char *value, int length)
{
	int i, end;

	end = MAMStringLength(value, length);
	for (i = 0; i < end; i++)
		putchar(value[i] >= 0x20 && value[i] < 0x7f ? value[i] : '?');
}

static void PrintMAMAttribute(int id, int format, unsigned char *value, int length)
{
	struct mam_attribute *attr;
	unsigned long width;
	int i, size;

	attr = LookupMAMAttribute(id);

	if (attr == NULL)
	{
		printf("CartridgeAttribute[0x%04x]: ", id);
		if (format == MAM_FORMAT_ASCII || format == MAM_FORMAT_TEXT)
		{
			putchar('\'');
			PrintMAMString(value, length);
			putchar('\'');
		}
		else
		{
			PrintMAMHex(value, length);
		}
		putchar('\n');
		return;
	}

	if (attr->type == MAM_USAGE && (length == 90 || length == 60))
	{
		size = length / MAM_USAGE_FIELDS;
		for (i = 0; i < MAM_USAGE_FIELDS; i++)
		{
			printf("%s%s: ", attr->name, MAMUsageFields[i]);
			PrintMAMNumber(value + i * size, size);
			putchar('\n');
		}
		return;
	}

	printf("%s: ", attr->name);

	/* Anything that is not the size we expect is printed in hex. */
	switch (attr->type)
	{
	case MAM_STRING:
		putchar('\'');
		PrintMAMString(value, length);
		putchar('\'');
		break;

	case MAM_VENDOR_SERIAL:
		if (length != 40)
		{
			PrintMAMHex(value, length);
			break;
		}
		putchar('\'');
		PrintMAMString(value, 8);
		if (MAMStringLength(value, 8) > 0 && MAMStringLength(value + 8, 32) > 0)
			putchar(' ');
		PrintMAMString(value + 8, 32);
		putchar('\'');
		break;

	case MAM_DEC:
		if (length < 1 || length > 8)
			PrintMAMHex(value, length);
		else
			PrintMAMNumber(value, length);
		break;

	case MAM_DENSITY:
		if (length != 1)
			PrintMAMHex(value, length);
		else
			printf("0x%02x", value[0]);
		break;

	case MAM_BLOCK:
		if (length != 8)
			PrintMAMHex(value, length);
		else if (MAMAllOnes(value, length, 0xff))
			printf("none");
		else if (MAMAllOnes(value, length, 0xfe))
			printf("unknown");
		else
			PrintMAMNumber(value, length);
		break;

	case MAM_MEDIUM_TYPE:
		if (length != 1)
			PrintMAMHex(value, length);
		else if (value[0] == 0x00)
			printf("data");
		else if (value[0] == 0x01)
			printf("cleaning");
		else if (value[0] == 0x80)
			printf("WORM");
		else
			printf("0x%02x", value[0]);
		break;

	case MAM_WIDTH:
		if (length < 1 || length > 4)
			PrintMAMHex(value, length);
		else
		{
			width = 0;
			for (i = 0; i < length; i++)
				width = (width << 8) + value[i];
			printf("%lu.%lu", width / 10, width % 10);
		}
		break;

	default:
		PrintMAMHex(value, length);
		break;
	}
	putchar('\n');
}

/* Send READ ATTRIBUTE. Returns the parameter data and its usable length.
 * This is never more than we allocated or NULL if the command failed.
 * If the data does not fit, ask again once with a bigger buffer.
 */
static unsigned char *RequestReadAttribute(DEVICE_TYPE fd, int service_action,
											int first_id, int *length,
											RequestSense_T *sense)
{
	CDB_T CDB;
	unsigned char *buffer;
	unsigned long available;
	int alloc_len = MAM_BUFFER_SIZE;
	int pass;

	for (pass = 0; ; pass++)
	{
		buffer = xzmalloc(alloc_len);

		CDB[0] = 0x8c;				/* READ ATTRIBUTE */
		CDB[1] = service_action;
		CDB[2] = 0;				/* obsolete / element address */
		CDB[3] = 0;
		CDB[4] = 0;
		CDB[5] = 0;				/* logical volume number */
		CDB[6] = 0;				/* reserved */
		CDB[7] = 0;				/* partition number */
		CDB[8] = (first_id >> 8) & 0xff;	/* first attribute identifier */
		CDB[9] = first_id & 0xff;
		CDB[10] = (alloc_len >> 24) & 0xff;	/* allocation length */
		CDB[11] = (alloc_len >> 16) & 0xff;
		CDB[12] = (alloc_len >> 8) & 0xff;
		CDB[13] = alloc_len & 0xff;
		CDB[14] = 0;				/* CACHE bit clear */
		CDB[15] = 0;				/* control */

		slow_bzero((char *)sense, sizeof(RequestSense_T));
		if (SCSI_ExecuteCommand(fd, Input, &CDB, 16, buffer, alloc_len, sense) != 0)
		{
			free(buffer);
			return NULL;
		}

		/* The first 4 bytes are AVAILABLE DATA, not counting themselves. */
		available = ((unsigned long)buffer[0] << 24) +
					((unsigned long)buffer[1] << 16) +
					((unsigned long)buffer[2] <<  8) +
					buffer[3];

		if (available > MAM_MAX_BUFFER_SIZE - 4)
			available = MAM_MAX_BUFFER_SIZE;
		else
			available += 4;

		if (available <= (unsigned long)alloc_len || pass > 0)
			break;

		free(buffer);
		alloc_len = available;
	}

	*length = available < (unsigned long)alloc_len ? (int)available : alloc_len;
	return buffer;
}

static void FreeMAMList(struct mam_list *list)
{
	free(list->id);
	free(list->printed);
	free(list);
}

/* ATTRIBUTE LIST: the 2 byte identifiers of the attributes that exist. */
static struct mam_list *RequestMAMList(DEVICE_TYPE fd, RequestSense_T *sense)
{
	struct mam_list *list;
	unsigned char *data;
	int length, i;

	data = RequestReadAttribute(fd, MAM_ATTRIBUTE_LIST, 0, &length, sense);
	if (data == NULL)
		return NULL;

	list = xzmalloc(sizeof(struct mam_list));
	list->count = length > 4 ? (length - 4) / 2 : 0;
	list->id = xzmalloc((list->count + 1) * sizeof(int));
	list->printed = xzmalloc(list->count + 1);

	for (i = 0; i < list->count; i++)
		list->id[i] = (data[4 + i * 2] << 8) + data[5 + i * 2];

	free(data);
	return list;
}

/* Print the attributes in ATTRIBUTE VALUES parameter data that we have not
 * printed already and return how many. An attribute is only accepted if it
 * fits, comes after the one before it and is in the list (if we have a list).
 * We stop at the first attribute that is not as we can no longer tell where
 * the next attribute starts.
 */
static int ParseMAMAttributes(unsigned char *data, int length, struct mam_list *list)
{
	int offset = 4;
	int previous = -1;
	int printed = 0;
	int id, format, attr_len, i;

	while (offset + 5 <= length)
	{
		id = (data[offset] << 8) + data[offset + 1];
		format = data[offset + 2] & 0x03;
		attr_len = (data[offset + 3] << 8) + data[offset + 4];

		if (attr_len > length - offset - 5 || id <= previous)
			break;

		i = 0;
		if (list != NULL)
		{
			for (i = 0; i < list->count && list->id[i] != id; i++)
				;
			if (i == list->count)
				break;
		}

		if (list == NULL || !list->printed[i])
		{
			PrintMAMAttribute(id, format, &data[offset + 5], attr_len);
			if (list != NULL)
				list->printed[i] = 1;
			printed++;
		}

		previous = id;
		offset += 5 + attr_len;
	}

	return printed;
}

static void ReportMAM(DEVICE_TYPE fd)
{
	RequestSense_T sense;
	struct mam_list *list;
	unsigned char *data;
	int length, i;

	list = RequestMAMList(fd, &sense);

	if (list == NULL)
	{
		/* Not ready (no cartridge) or no READ ATTRIBUTE at all means no
		 * MAM. Otherwise the drive may just not support ATTRIBUTE LIST,
		 * so try reading the values from the start.
		 */
		if (sense.ErrorCode != SENSE_CURRENT || sense.SenseKey != 0x05 ||
			sense.AdditionalSenseCode == 0x20)
		{
			return;
		}

		data = RequestReadAttribute(fd, MAM_ATTRIBUTE_VALUES, 0, &length, &sense);
		if (data != NULL)
		{
			ParseMAMAttributes(data, length, NULL);
			free(data);
		}
		return;
	}

	/* Each pass must print something new */
	for (;;)
	{
		for (i = 0; i < list->count && list->printed[i]; i++)
			;
		if (i == list->count)
			break;

		data = RequestReadAttribute(fd, MAM_ATTRIBUTE_VALUES, list->id[i],
									&length, &sense);
		if (data == NULL)
			break;

		if (ParseMAMAttributes(data, length, list) == 0)
		{
			free(data);
			break;
		}
		free(data);
	}

	FreeMAMList(list);
}

static void ReportSerialNumber(DEVICE_TYPE fd)
{
	/*	Actually ignore a bad sense reading, like might happen if the
		tape drive does not support the inquiry page 0x80. 
	*/

	RequestSense_T sense;
	CDB_T CDB;

#define WILD_SER_SIZE 30
unsigned char buffer[WILD_SER_SIZE]; /* just wildly overestimate serial# length! */

	int i, lim;
	char *bufptr; 

	CDB[0] = 0x12;			/* INQUIRY */
	CDB[1] = 1;				/* EVPD = 1 */
	CDB[2] = 0x80;			/* The serial # page, hopefully. */
	CDB[3] = 0;				/* reserved */
	CDB[4] = WILD_SER_SIZE;
	CDB[5] = 0;

	if (SCSI_ExecuteCommand(fd, Input, &CDB, 6, &buffer, sizeof(buffer), &sense) != 0)
	{
		/* PrintRequestSense(&sense); */ /* zap debugging output :-) */
		/* printf("No Serial Number: None\n"); */
		return; 
	}

	/* okay, we have something in our buffer. Byte 3 should be the length of
	the sernum field, and bytes 4 onward are the serial #. */

	lim = (int)buffer[3];
	if (lim > WILD_SER_SIZE - 4)
		lim = WILD_SER_SIZE - 4;
	bufptr = (char *)&(buffer[4]);

	printf("SerialNumber: '");
	for (i=0;i<lim;i++)
	{
		putchar(*bufptr++);
	}
	printf("'\n");
}

/*  Read Block Limits! */

void ReportBlockLimits(DEVICE_TYPE fd)
{
	RequestSense_T sense;
	CDB_T CDB;
	unsigned char buffer[6];

	CDB[0] = 0x05;	/* READ_BLOCK_LIMITS */
	CDB[1] = 0;
	CDB[2] = 0;
	CDB[3] = 0;		/* 1-5 all unused. */
	CDB[4] = 0;
	CDB[5] = 0; 

	slow_bzero((char *)&sense,sizeof(RequestSense_T));
	if (SCSI_ExecuteCommand(fd, Input, &CDB, 6, buffer, 6, &sense) != 0)
	{
		return;
	}

	/* okay, but if we did get a result, print it: */
	printf("MinBlock: %d\n", (buffer[4] << 8) + buffer[5]);
	printf("MaxBlock: %d\n", (buffer[1] << 16) + (buffer[2]<<8) + buffer[3]);
}

/* Do a READ_POSITION. This may not be always valid, but (shrug). */
void ReadPosition(DEVICE_TYPE fd)
{
	RequestSense_T sense;
	CDB_T CDB;
	unsigned char buffer[20];
	unsigned int position;

	CDB[0] = 0x34;		/* READ_POSITION */
	CDB[1] = 0;
	CDB[2] = 0;
	CDB[3] = 0;			/* 1-9 all unused. */
	CDB[4] = 0;
	CDB[5] = 0;
	CDB[6] = 0;
	CDB[7] = 0;
	CDB[8] = 0;
	CDB[9] = 0;

	slow_bzero((char *)&sense, sizeof(RequestSense_T));

	SCSI_Set_Timeout(2); /* set timeout to 2 seconds! */

	/* if we don't get a result (e.g. we issue this to a disk drive), punt. */
	if (SCSI_ExecuteCommand(fd, Input, &CDB, 10, buffer, 20, &sense) != 0)
	{
		return;
	}

	SCSI_Default_Timeout(); /* reset it to 5 minutes, sigh! */
	/* okay, but if we did get a result, print it: */

#define RBL_BOP 0x80
#define RBL_EOP 0x40
#define RBL_BCU 0x20
#define RBL_BYCU  0x10
#define RBL_R1 0x08
#define RBL_BPU 0x04
#define RBL_PERR 0x02

	/* If we have BOP, go ahead and print that. */
	if (buffer[0]&RBL_BOP)
	{
		printf("BOP: yes\n");
	}

	/* if we have valid data, print it: */
	if (buffer[0]&RBL_BPU)
	{
		printf("Block Position: -1");
	}
	else
	{
		position = (unsigned int)(((unsigned int)buffer[4] << 24) +
								  ((unsigned int)buffer[5] << 16) +
								  ((unsigned int)buffer[6] <<  8) +
									buffer[7]);

		printf("Block Position: %d\n",position);
	}
}

/* Test unit ready: This will tell us whether the tape drive
 * is currently ready to read or write.
 */

/* The sense data is returned so the caller can tell why the unit is not
 * ready.
 */
int TestUnitReady(DEVICE_TYPE fd, RequestSense_T *sense)
{
	CDB_T CDB;
	unsigned char buffer[6];
	int tries;

	for (tries = 0; tries < 2; tries++)
	{
		CDB[0] = 0x00;		/* TEST_UNIT_READY */
		CDB[1] = 0;
		CDB[2] = 0;
		CDB[3] = 0;			/* 1-5 all unused. */
		CDB[4] = 0;
		CDB[5] = 0;

		slow_bzero((char *)sense,sizeof(RequestSense_T));
		if (SCSI_ExecuteCommand(fd,Input,&CDB,6,buffer,0,sense)==0)
		{
			printf("Ready: yes\n");
			return 1;
		}

		/* NO SENSE or RECOVERED ERROR: the command completed. */
		if (sense->ErrorCode == SENSE_CURRENT && sense->SenseKey <= 0x01)
		{
			printf("Ready: yes\n");
			return 1;
		}

		/* A UNIT ATTENTION (e.g. a cartridge was just loaded) or an error
		 * from an earlier command was reported instead of running the
		 * command, so try it once more.
		 */
		if (sense->ErrorCode != SENSE_DEFERRED &&
			(sense->ErrorCode != SENSE_CURRENT || sense->SenseKey != 0x06))
		{
			break;
		}
	}

	printf("Ready: no\n");
	return 0;
}

/* Can the MAM be read although the unit is not ready? 02/3A04 (IBM,
 * Quantum) and 02/0402 (HPE) mean the cartridge is seated but not loaded.
 * We do not try otherwise, as some drives return the attributes of the
 * last cartridge after it has been removed.
 */
static int MAMAccessible(RequestSense_T *sense)
{
	/* NOT READY, for this command rather than an earlier one */
	if (sense->ErrorCode != SENSE_CURRENT || sense->SenseKey != 0x02)
		return 0;

	if (sense->AdditionalSenseCode == 0x3a && sense->AdditionalSenseCodeQualifier == 0x04)
		return 1;

	if (sense->AdditionalSenseCode == 0x04 && sense->AdditionalSenseCodeQualifier == 0x02)
		return 1;

	return 0;
}

/* We write a filemarks of 0 before going to grab position, in order
 * to insure that data in the buffer is not a problem. 
 */

int WriteFileMarks(DEVICE_TYPE fd,int count)
{
	RequestSense_T sense;
	CDB_T CDB;
	unsigned char buffer[6];

	CDB[0] = 0x10;  /* WRITE_FILE_MARKS */
	CDB[1] = 0;
	CDB[2] = (unsigned char)(count >> 16);
	CDB[3] = (unsigned char)(count >> 8);
	CDB[4] = (unsigned char)count;
	CDB[5] = 0; 

	/* we really don't care if this command works or not, sigh.  */
	slow_bzero((char *)&sense, sizeof(RequestSense_T));
	if (SCSI_ExecuteCommand(fd, Input, &CDB, 6, buffer, 0, &sense) != 0)
	{
		return 1;
	}

	return 0;
}


/* This will get the SCSI ID and LUN of the target device, if such
 * is available from the OS. Currently only Linux supports this,
 * but other drivers could, if someone wants to write a 
 * SCSI_GetIDLun function for them. 
 */
#ifdef HAVE_GET_ID_LUN

static void ReportIDLun(DEVICE_TYPE fd)
{
	scsi_id_t *scsi_id;

	scsi_id = SCSI_GetIDLun(fd);
	if (!scsi_id)
		return;
	printf("SCSI ID: %d\nSCSI LUN: %d\n", scsi_id->id, scsi_id->lun);
}

#endif

/* we only have one argument: "-f <device>". */
int main(int argc, char **argv)
{
	DEVICE_TYPE fd;
	RequestSense_T sense;
	char *filename;

	argv0=argv[0];

	if (argc != 3)
	{
		usage();
	}

	if (strcmp(argv[1],"-f")!=0)
	{
		usage();
	}
	filename=argv[2];

	fd=SCSI_OpenDevice(filename);

	/* Now to call the various routines: */
	ReportInquiry(fd);
	ReportSerialNumber(fd);
	ReportTapeAlert(fd);
	ReportBlockLimits(fd); 

#ifdef HAVE_GET_ID_LUN
	ReportIDLun(fd);
#endif

	/* okay, we should only report position if the unit is ready :-(. */
	if (TestUnitReady(fd, &sense))
	{
		ReportCompressionPage(fd); 
		ReadPosition(fd); 
		ReportTapeCapacity(fd);		/* only if we have it */
		ReportConfigPage(fd);		/* only valid if unit is ready. */
		ReportPartitionPage(fd); 
		ReportMAM(fd);			/* cartridge memory lines go last */
	}
	else if (MAMAccessible(&sense))
	{
		ReportMAM(fd);
	}

	exit(0);
}
