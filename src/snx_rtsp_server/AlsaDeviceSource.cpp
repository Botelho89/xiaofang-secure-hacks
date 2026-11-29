/* ---------------------------------------------------------------------------
** This software is in the public domain, furnished "as is", without technical
** support, and with no warranty, express or implied, as to its usefulness for
** any purpose.
**
** AlsaDeviceSource.cpp
** 
** V4L2 Live555 source 
**
** -------------------------------------------------------------------------*/

#include <fcntl.h>
#include <sstream>

// libv4l2
//#include <linux/videodev2.h>
//#include <libv4l2.h>

// project
#include "AlsaDeviceSource.h"

// ---------------------------------
// ALSA FramedSource Stats
// ---------------------------------
static const int ALSA_STATS_LOG_INTERVAL_SEC = 60;

int  AlsaDeviceSource::Stats::notify(int tv_sec, int framesize)
{
	m_fps++;
	m_size+=framesize;
	if (m_fps_sec == 0)
	{
		m_fps_sec = tv_sec;
	}
	else if (tv_sec < m_fps_sec || (tv_sec - m_fps_sec) >= ALSA_STATS_LOG_INTERVAL_SEC)
	{
		int elapsed = tv_sec - m_fps_sec;
		if (elapsed > 0)
		{
			fprintf(stderr, "audio %s tv_sec: %d, framecount: %d, bitrate: %d kbps\n",
			        m_msg.c_str(), tv_sec, m_fps / elapsed,
			        (int)((long long)m_size / (128LL * elapsed)));
		}
		m_fps_sec = tv_sec;
		m_fps = 0;
		m_size = 0;
	}
	return m_fps;
}

// ---------------------------------
// V4L2 FramedSource
// ---------------------------------
AlsaDeviceSource* AlsaDeviceSource::createNew(UsageEnvironment& env, int outputFd, unsigned int queueSize, bool useThread) 
{ 	
	AlsaDeviceSource* source = NULL;
	source = new AlsaDeviceSource(env, outputFd, queueSize, useThread);
	return source;
}

// Constructor
AlsaDeviceSource::AlsaDeviceSource(UsageEnvironment& env, int outputFd, unsigned int queueSize, bool useThread) 
	: FramedSource(env), 
	m_in("in"), 
	m_out("out") , 
	m_outfd(outputFd),
	m_queueSize(queueSize)
{

	m_eventTriggerId = envir().taskScheduler().createEventTrigger(AlsaDeviceSource::deliverFrameStub);
	memset(&m_mutex, 0, sizeof(m_mutex));
	pthread_mutex_init(&m_mutex, NULL);
	m_lastPresentationTime.tv_sec = 0;
	m_lastPresentationTime.tv_usec = 0;
}

// Destructor
AlsaDeviceSource::~AlsaDeviceSource()
{	
	envir().taskScheduler().deleteEventTrigger(m_eventTriggerId);
	pthread_mutex_destroy(&m_mutex);
}

// thread mainloop
void* AlsaDeviceSource::thread()
{
	return NULL;
}

// getting FrameSource callback
void AlsaDeviceSource::doGetNextFrame()
{

	int isQueueEmpty = 0;
	//printf("AlsaDeviceSource::doGetNextFrame\n");
	pthread_mutex_lock (&m_mutex);
	isQueueEmpty = m_captureQueue.empty();
	pthread_mutex_unlock (&m_mutex);
	
	if(!isQueueEmpty)
		deliverFrame();

}

// stopping FrameSource callback
void AlsaDeviceSource::doStopGettingFrames()
{
	FramedSource::doStopGettingFrames();
}

// deliver frame to the sink
void AlsaDeviceSource::deliverFrame()
{			
	if (isCurrentlyAwaitingData()) 
	{
		Frame * frame = NULL;
		pthread_mutex_lock(&m_mutex);
		if (!m_captureQueue.empty())
		{
			frame = m_captureQueue.front();
			m_captureQueue.pop_front();
		}
		pthread_mutex_unlock(&m_mutex);

		if (frame != NULL)
		{				
			if ((unsigned)frame->m_size > fMaxSize) 
			{
				fFrameSize = fMaxSize;
				fNumTruncatedBytes = frame->m_size - fMaxSize;
			} 
			else 
			{
				fFrameSize = frame->m_size;
				fNumTruncatedBytes = 0;
			}

			// G.711 A-law 8kHz mono: 1 byte = 1 sample = 125 microseconds
			fDurationInMicroseconds = ((unsigned long long)fFrameSize * 1000000ULL) / SAMPLE_RATE;

			struct timeval now;
			gettimeofday(&now, NULL);

			if (m_lastPresentationTime.tv_sec == 0) {
				fPresentationTime = now;
			} else {
				fPresentationTime = m_lastPresentationTime;
				fPresentationTime.tv_usec += fDurationInMicroseconds;
				if (fPresentationTime.tv_usec >= 1000000) {
					fPresentationTime.tv_sec += fPresentationTime.tv_usec / 1000000;
					fPresentationTime.tv_usec %= 1000000;
				}

				// Only resync if wall clock drifted by more than 300ms (e.g. clock step or severe lag)
				long long diff_us = ((long long)now.tv_sec - fPresentationTime.tv_sec) * 1000000LL +
				                    ((long long)now.tv_usec - fPresentationTime.tv_usec);
				if (diff_us > 300000LL || diff_us < -300000LL) {
					fPresentationTime = now;
				}
			}
			m_lastPresentationTime = fPresentationTime;

			m_out.notify(fPresentationTime.tv_sec, frame->m_size);
			
			memcpy(fTo, frame->m_buffer, fFrameSize);
			delete frame;

			// send Frame to the consumer
			FramedSource::afterGetting(this);
		}
	}
}
	
// FrameSource callback on read event
int AlsaDeviceSource::getNextFrame() 
{

	return 0;

}	


void AlsaDeviceSource::audiocallback(const struct timeval *tv, 
		void *data, 
		size_t len,
		void *cbarg)
{

	if(data == NULL || len == 0) {
		fprintf(stderr, "data is null or len is zero\n");
		return;
	}
	// Do something here

	processFrame((char *)data,(int)len,*tv);

}

		
void AlsaDeviceSource::processFrame(char * frame, int frameSize, const timeval &ref) 
{
	timeval tv;
	gettimeofday(&tv, NULL);												
	timeval diff;
	timersub(&tv,&ref,&diff);
		
	std::list< std::pair<unsigned char*,size_t> > frameList = this->splitFrames((unsigned char*)frame, frameSize);
	while (!frameList.empty())
	{
		std::pair<unsigned char*,size_t> & frame = frameList.front();
		size_t size = frame.second;
		char* buf = new char[size];
		memcpy(buf, frame.first, size);
		queueFrame(buf,size,ref);

		//LOG(DEBUG) << "queueFrame\ttimestamp:" << ref.tv_sec << "." << ref.tv_usec << "\tsize:" << frameSize <<"\tdiff" <<  (diff.tv_sec*1000+diff.tv_usec/1000) << "ms\tqueue:" << m_captureQueue.size();		
		if (m_outfd != -1) write(m_outfd, buf, size);

		frameList.pop_front();
	}			
}	

// post a frame to fifo
void AlsaDeviceSource::queueFrame(char * frame, int frameSize, const timeval &tv) 
{
	pthread_mutex_lock (&m_mutex);
	while (m_captureQueue.size() >= m_queueSize)
	{
		//LOG(DEBUG) << "Queue full size drop frame size:"  << (int)m_captureQueue.size() << " \n";

		delete m_captureQueue.front();
		m_captureQueue.pop_front();
	}
	m_captureQueue.push_back(new Frame(frame, frameSize, tv));
	pthread_mutex_unlock (&m_mutex);
	
	// post an event to ask to deliver the frame
	envir().taskScheduler().triggerEvent(m_eventTriggerId, this);
}	

// split packet in frames					
std::list< std::pair<unsigned char*,size_t> > AlsaDeviceSource::splitFrames(unsigned char* frame, unsigned frameSize) 
{				
	std::list< std::pair<unsigned char*,size_t> > frameList;
	if (frame != NULL)
	{
		frameList.push_back(std::make_pair<unsigned char*,size_t>(frame, frameSize));
	}
	return frameList;
}


	
