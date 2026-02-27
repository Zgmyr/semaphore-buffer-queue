/*  Author: Zachary Gmyr
 *  Date: 02-26-2026
 *
 *  Description: (fix later) semaphores, producer-consumer, circular buffer, SystemV shared memory
 *	Simulates a producer-consumer relationship by spawning two children that put/remove items from a shared
 *	memory circular buffer queue. The parent allocates shared memory for a Buffer struct containing semaphores
 *	for controlling mutually exclusive (binary) access to the buffer queue, counters that issue blocking wait
 *	when the buffer is empty or full, the circular queue that items are put/removed from, and a history array
 *	which logs all consumed items. Race conditions are controlled by using the Buffer's semaphores to create
 *	synchronization between the producer & consumer child processes. At the end, the parent displays the reamining
 *	contents of the circular buffer queue then displays the buffer history in chunks.
 *
 *	The producer child executes in an infinite loop for a duration specified in the options. It generates an item
 *	(random number 0..99) and enters a CRITICAL SECTION (put) to add the item to the end of the queue. The logic
 *	for controlled access of this process using semaphores is contained in producer().
 *
 *	The consumer child executes in an infinite loop for a duration specified in the options, or until the buffer
 *	history is full. It enters a CRITICAL SECTION (remove) to take the first item up in the queue and then consumes
 *	it by adding the item to the buffer's history log. The logic for controlled access of this process using
 *	semaphores is contained in consumer().
 *
 * Additional Notes:
 *	- See the options description below for adjusting the buffer queue/history size + simulation duration & throughput.
 *	- Ctrl+C (SIGINT) may be issued at any time to terminate producer/consumer children and stop early.
 */

#include <iostream>
#include <stdio.h>
#include <semaphore.h>
#include <unistd.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <sys/shm.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <string.h>
#include <limits>


/* OPTIONS DESCRIPTION:
 *	Modify these MACROs to adjust the producer-consumer simulation.
 *
 * 	BUF_SIZE	-> size of circular buffer queue used by producer/consumer
 *
 * 	CONSUME_LIMIT	-> size of consumed item history to be stored (stops consuming when full)
 *
 * 	DURATION	-> duration in seconds before producer/consumer child processes terminate
 * 				Ctrl+C (SIGINT) issues termination for children if you decide to stop early
 *
 * 	SLOW_MODE	-> 'false' (normal) no sleep issued | maximum throughput
 * 		       		history fills quickly & terminal is flooded
 *			OR
 * 			   'true'  2sec consume & 1sec produce | simulates item made/used
 * 			   	history may not fill entirely, and terminal outputs slower for easier reading
 */

/* BUFFER OPTIONS */
#define BUF_SIZE 10          // size of buffer queue
#define CONSUME_LIMIT 2000   // size of buffer history

/* SIMULATION OPTIONS */
#define DURATION 30	     // duration (sec) to run producer/consumer
#define SLOW_MODE false      // 'false' (normal) max throughput || 'true' (slow) reduced throughput



using namespace std;



/* circular Buffer queue structure + semaphores */
typedef struct {
	/* semaphores for access control */
	sem_t mutex;   // binary semaphore
	sem_t empty;   // initialized to BUF_SIZE (empty slots available)
	sem_t full;    // initialized to 0 (filled slots available)
	
	/* Buffer queue + in/out index */
	int queue[BUF_SIZE];   // circular buffer size BUF_SIZE
	int in;   // points to next insertion
	int out;  // points to next removal
	
	/* history output of consumer */
	int history[CONSUME_LIMIT];
	int hisIndex;  // counter for history
} Buffer;

/* Producer & Consumer PIDs */
pid_t producerPID = -1;
pid_t consumerPID = -1;


/* signal handlers */

/*  alrmHandler:
 *  	Signal handler for 30s SIGALRM signal triggered for both producer &
 *  	consumer child processes to trigger end of execution.
 */
void alrmHandler(int sig) {
	exit(EXIT_SUCCESS);
}

/*  ctrlCHandler:
 *  	Signal handler for SIGINT (Ctrl+C) triggered by parent, likely during
 *  	wait() call for children to terminate. Cleans up child processes & allows
 *  	parent to resume from wait() state for shared memory cleanup.
 */
void ctrlCHandler(int sig) {
	const char ctrlCMsg[] = "CTRL+C Interrupt Detected: terminating children...\n";
	write(STDOUT_FILENO, ctrlCMsg, sizeof(ctrlCMsg) - 1);

	// terminate producer/consumer children
	kill(producerPID, SIGKILL);
	kill(consumerPID, SIGKILL);
}


/* Producer/Consumer/Buffer Functions */

/*  produce:
 *  	Generates a random number to be returned so that the producer may add this item
 *  	to the circular buffer queue.
 *
 *  	If 'SLOW_MODE' macro is enabled (true), sleep is issued for 1 seconds to simulate
 *  	the producer "producing" the item & slow terminal output.
 */
int produce(void) {
	if ( SLOW_MODE ) // MACRO setting
		sleep(1); // simulate time "producing" an item
	
	return rand() % 100; // random # 0..99
}

/*  consume:
 *  	Accepts a Buffer struct & an item (previously consumed from the buffer queue), &
 *  	adds this item to a history of consumed items inside the Buffer struct. Returns
 *  	true on success. If the history is full (CONSUME_LIMIT), then return false to signal
 *  	consumer to exit.
 *
 *  	If 'SLOW_MODE' macro is enabled (true), sleep is issued for 2 seconds to simulate
 *  	the consumer "consuming" the item & slow terminal output.
 */
bool consume(Buffer* buf, int item) {
	if ( SLOW_MODE )  // MACRO setting
		sleep(2); // simulate time "consuming" the item
	
	// check if consumed is full
	if (buf->hisIndex == CONSUME_LIMIT)
		return false;

	// add item to consumed of buffer & increment counter
	buf->history[buf->hisIndex++] = item;

	return true;
}

/*  put:
 *  	Accepts a Buffer struct containing a circular queue of size BUF_SIZE and inserts
 *  	a value at the next position indicated by the insert index 'in', then increments
 *  	'in' to the next position in the circular buffer. Output is shown for the item
 *  	added by the producer along with PID.
 *
 *  	This function performs a CRITICAL SECTION operation on shared memory & should be
 *  	accessed mutually exclusive from the remove function (consumer process). Full
 *  	conditions are not written because overflow/underflow + mutual exclusion is
 *  	handled by semaphores contained in the Buffer struct, controlled from producer()
 *  	and consumer() functions.
 */
void put(Buffer* buf, int item) {
	// insert item
	buf->queue[buf->in] = item;

	cout << "Producer PID=" << getpid() << ": ADD >> " << item << " >> queue\n\n";

	// increment in counter
	buf->in = (buf->in + 1) % BUF_SIZE;
}

/*  remove:
 *  	Accepts a Buffer struct containing a circular queue of size BUF_SIZE & removes
 *  	+ returns the value indicated by the output index 'out', then increments 'out'
 *  	to the next position in the circular buffer. Output is shown of the item removed
 *  	by the consumer along with PID.
 *
 *  	This function performs a CRITICAL SECTION operation on shared memory & should be
 *  	accessed mutually exclusive from the put function (producer process). Empty
 *  	conditions are not written because overflow/underflow + mutual exclusion is
 *  	handled by semaphores contained in the Buffer struct, controlled from producer()
 *  	and consumer() functions.
 */
int remove(Buffer* buf) {
	// grab last item
	int item = buf->queue[buf->out];
	
	cout << "Consumer PID=" << getpid() << ": REMOVE << " << item << " << queue\n\n";

	// increment out counter (pop)
	buf->out = (buf->out + 1) % BUF_SIZE;
	return item;
}

/*  producer:
 *  	This function should only be called from the producer child process, and uses a
 *  	shared memory Buffer struct to synchronize with a separate consumer child process.
 *  	Should execute within the infinite producer loop until signaled to terminate via
 *  	SIGALRM signal set directly after the producer's fork.
 *
 *  	Accepts a Buffer struct containing semaphores (binary & counters) which are used
 *  	as conditional checks for inserting a produced item into the Buffer's circular
 *  	queue — CRITICAL SECTION. The mutex semaphore guarantees mutually exclusive access
 *  	to the Buffer queue. The producer waits on available 'empty' resources in the
 *  	circular queue, and signals 'full' after inserting an item.
 */
void producer(Buffer* buf) {
	// repeat produce-loop until signaled to terminate
	do {
		int item = produce();   // rand 0..99

		sem_wait(&buf->empty);  // wait on empty resources available
		sem_wait(&buf->mutex);  // wait for mutex (entering critical section)
		
		put(buf, item);                 /* CRITICAL SECTION */
		
		sem_post(&buf->mutex);  // signal on mutex (left critical section)
		sem_post(&buf->full);   // signal on filled resource available
	} while( true );
}

/*  consumer:
 *  	This function should only be called from the consumer child process, and uses a
 *  	shared memory Buffer struct to synchronize with a separate producer child process.
 *  	Should execute within the infinite consumer loop until signaled to terminate via
 *  	SIGALRM signal set directly after the consumer's fork, with the exception that the
 *  	Buffer's consumption 'history' is full — in which we break and terminate early.
 *
 *  	Accepts a Buffer struct containing semaphores (binary & counters) which are used
 *  	as conditional checks for removing a consumable item from the Buffer's circular
 *  	queue — CRITICAL SECTION. The mutex semaphore guarantees mutually exclusive access
 *  	to the Buffer queue. The consumer waits on 'full' resources (items in the circular
 *  	queue), and signals 'empty' resources available when removing an item.
 */
void consumer(Buffer* buf) {
	// repeat consume-loop until signaled to terminate OR Buffer 'history' is full
	do {
		sem_wait(&buf->full);	// wait on filled resource available
		sem_wait(&buf->mutex);	// wait for mutex (entering critical section)

		int item = remove(buf);         /* CRITICAL SECTION */

		sem_post(&buf->mutex);	// signal on mutex (left critical section)
		sem_post(&buf->empty);	// signal on empty resource available
		
		// consume item by adding to Buffer history
		if ( !consume(buf, item) ) {
			cout << "Consumer PID=" << getpid() << ": Buffer history is FULL (Exiting)\n\n";
			break;
		}
	} while ( true );

	// terminate consumer child upon full Buffer history
	exit(EXIT_SUCCESS);
}



int main(int argc, char* argv[]) {

	// create shared memory for Buffer (semaphores + queue)
	const int sh_key = ftok("producerConsumer.cpp", 0);
	const int shm_id = shmget(sh_key, sizeof(Buffer), IPC_CREAT | 0666);

	if (shm_id == -1) {
		perror("shmget for Buffer");
		exit(EXIT_FAILURE);
	}

	Buffer* buf = (Buffer*)shmat(shm_id, NULL, 0);

	if (buf == (void*) -1) {
		perror("shmat for Buffer");
		exit(EXIT_FAILURE);
	}


	// initialize Buffer shared memory
	
	/* semaphores */
	sem_init(&buf->mutex, 1, 1);
	sem_init(&buf->empty, 1, BUF_SIZE);
	sem_init(&buf->full, 1, 0);
	
	/* queue + in/out index */
	memset(buf->queue, 0, sizeof(buf->queue));
	buf->in = 0;
	buf->out = 0;

	/* output history + index */
	memset(buf->history, 0, sizeof(buf->history));
	buf->hisIndex = 0;


	// fork producer child
	producerPID = fork();  // GLOBAL variable (initially -1)
	if ( producerPID < 0 ) {
		// cleanup + terminate on failed fork
		shmdt(buf);
		shmctl(shm_id, IPC_RMID, NULL);
		perror("fork producer");
		exit(EXIT_FAILURE);
	}
	else if ( producerPID == 0 ) {  // CHILD 
		alarm(DURATION);        // set SIGALRM
		signal(SIGALRM, alrmHandler);

		srand(time(0)); // seed RNG for producer

		producer(buf); // enter loop

		fprintf(stderr, "Producer PID=%d: returned from loop!\n",getpid());
		exit(EXIT_FAILURE); // catch if producer returns somehow
	}

	cout << "Parent PID=" << getpid() << ": launched producer child PID=" << producerPID << "\n\n";

	// fork consumer child
	consumerPID = fork();  // GLOBAL variable (initially -1)
	if ( consumerPID < 0 ) {
		// cleanup + terminate on failed fork
		shmdt(buf);
		shmctl(shm_id, IPC_RMID, NULL);
		perror("fork consumer");
		exit(EXIT_FAILURE);
	}
	else if ( consumerPID == 0 ) {  // CHILD
		alarm(DURATION);   	// set SIGALRM
		signal(SIGALRM, alrmHandler);
		
		consumer(buf);	// enter loop

		fprintf(stderr, "Consumer PID=%d: returned from loop!\n",getpid());
		exit(EXIT_FAILURE); // catch if consumer returns somehow
	}

	cout << "Parent PID=" << getpid() << ": launched consumer child PID=" << consumerPID << "\n\n";

	// PARENT: wait for both children
	signal(SIGINT, ctrlCHandler); // register handler for CTRL+C
	while ( wait(NULL) > 0 ); /* producer & consumer must terminate */
	
	cout << "Parent PID=" << getpid() << ": both producer + consumer children have terminated\n\n";

	// output final results of buffer
	cout << "Remaining Buffer queue contents:\n";
	for (int i=0; i<BUF_SIZE; i++)
		cout << "[" << i << "] = " << buf->queue[i] << "\n";

	cout << "Press 'ENTER' to print Buffer history...\n";
	cin.ignore(numeric_limits<streamsize>::max(), '\n');
	
	for (int i=0; i<CONSUME_LIMIT; i++) {
		// print history contents
		printf("[%3d] = %2d", i, buf->history[i]);

		// formatted spacing & line breaks
		if ( i != 0 && i % 10 == 0)
			cout << "\n";
		else
			cout << ", ";

		// page by 200 items
		if ( i != 0 && i % 200 == 0) {
			cout << "Press 'ENTER' to print next 200 items...\n";
			cin.ignore(numeric_limits<streamsize>::max(), '\n');
		}
	}
	cout << "\n";
	
	// cleanup + terminate
	shmdt(buf);
	shmctl(shm_id, IPC_RMID, NULL);

	return 0;
}


