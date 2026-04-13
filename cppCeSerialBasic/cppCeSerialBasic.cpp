#include <iostream>
#include <string>
#include <thread>
#include <vector>
#include <deque>
#include <ctime>
#include <algorithm>
#include <GL/freeglut.h>
#include <atomic>
#include <mutex>
#include <ceserial.h>
#include <mysql.h>

ceSerial *comPortObj;
std::atomic<bool> exitFlag = false;
std::atomic<bool> glutInitialized = false;

std::deque<double> dataDec = {};
std::deque<double> renderDec = {};
int dataDecBuffer = 350;
int opCounter = 0;

std::mutex renderLock;

//mysql related
MYSQL * mysqlConnObj;
bool mysqlReady = false;

//mysql functions
void handleMysqlInitialization(std::string host, 
	std::string user, std::string password, std::string dbname, int portNo)
{
	mysqlConnObj = mysql_init(NULL);
	if (mysqlConnObj == NULL)
	{
		std::cout << "Error: can’t create MySQL-descriptor\n";
		return;
	}

	if (!mysql_real_connect(mysqlConnObj, host.c_str(), user.c_str(), password.c_str(),
		dbname.c_str(), portNo, NULL, 0))
	{
		std::cout << "Error: connect to database %s\n" << mysql_error(mysqlConnObj) << "\n";
		return;
	}
	else
	{
		std::cout << "MySQL connection successful\n";
		mysqlReady = true;
	}
}

void dropMysql()
{
	if (mysqlReady)
	mysql_close(mysqlConnObj);
}

int getLastDBId()
{
	if (mysqlReady)
	{
		int qr = mysql_query(mysqlConnObj,"SELECT MAX(dhId) FROM data_storage; ");
		MYSQL_RES *mresult = mysql_store_result(mysqlConnObj);
		if (mresult != NULL)
		{
			MYSQL_ROW row = mysql_fetch_row(mresult);
			std::string s = row[0];
			return atoi(s.c_str());
		}
	}
	return -1;
}

void appendToDB(int index, int value)
{
	if (mysqlReady && mysqlConnObj != nullptr)
	{
		std::string request = "";
		std::string requestBlock = "";
		requestBlock = std::to_string(index) + "," + std::to_string(value);
		request = "INSERT INTO data_storage VALUES(" + requestBlock + ")";
		int queryResult = mysql_query(mysqlConnObj, request.c_str());
		if (queryResult != 0) 
			std::cout << "Query execultion error! OpCount is " << opCounter << "\n";
	}
	else if (mysqlConnObj == nullptr)
	{
		std::cout << "Mysql object is NULL!\n";
	}
	else
	{
		std::cout << "Mysql request not executed for whatever reason!\n";
	}
}

//main app loop
void appLoop()
{
	while (true)
	{
		std::string exitCall = "bananas";
		std::cout << "Type \"exit\" to close app\n";
		std::cin >> exitCall;
		if (exitCall == "exit")
		{
			exitFlag = true;
			break;
		}
	}
}

//do rendering

void cbDisplay()
{
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();

	gluOrtho2D(0, dataDecBuffer, -200, 200);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();

	double cx = 0;
	double cy = 0;

	glColor3d(1, 0, 0);

	renderLock.lock();
	
	glBegin(GL_LINE_STRIP);
	for (int cVal : renderDec)
	{
		cy = cVal;

		glVertex2d(cx, cy);		

		cx += 1.0;
	}
	glEnd();

	renderLock.unlock();

	glutSwapBuffers();
}

void cbReshape(int w, int h)
{
	glViewport(0, 0, w, h);
}

void renderChart()
{	
	while (true)
	{
		if (exitFlag) break;

		if (!glutInitialized)
		{
			int argc = 1;
			char *argv[1] = { (char*)" " };
			glutInit(&argc, argv);
			glutInitDisplayMode(GLUT_RGB | GLUT_DEPTH | GLUT_DOUBLE);
			glutInitWindowSize(800, 600);
			glutCreateWindow("Chart");
			glutDisplayFunc(cbDisplay);
			glutReshapeFunc(cbReshape);
			glutInitialized = true;
		}

		cbDisplay();
		glutMainLoopEvent();
	}
}

//sender mode func
void runSender()
{

	srand(time(NULL));

	long long int counter = 0;

	while (true)
	{
		if (exitFlag) break;

		int val = 175 * sin(10 * (double)counter*3.14 / 180) + (rand() % 51 - 25);

		std::string strVal = std::to_string(val) + "\n";

		comPortObj->Delay(50);
		comPortObj->Write(strVal.c_str());

		counter++;
	}
}

//parse data text
void parseText(std::string dataStr, std::vector<int> &dataRecv)
{
	dataRecv.clear();
	std::string anStr = "";
	char cc = ' ';
	if (dataStr.length() > 0)
	{
		for (int i = 0; i < dataStr.length(); i++)
		{
			cc = dataStr[i];
			if (cc == '\n' || cc=='\0')
			{
				dataRecv.push_back(atoi(anStr.c_str()));
				anStr = "";
			}
			else 
			{
				anStr += cc;
			}
		}		
	}
}


//receiver mode func
void runReceiver()
{
	while (true)
	{
		if (exitFlag) break;

		bool successFlag = false;
		comPortObj->Delay(50);
		int dataSize = comPortObj->GetDataSize();

		std::string dataRead = "";
		successFlag = false;
		int byteCnt = 0;
		do
		{
			char c = comPortObj->ReadChar(successFlag);
			if (successFlag)
			{
				dataRead += c;
				byteCnt++;
			}
			if (exitFlag) break;
		} while (successFlag);

		if (byteCnt > 0)
		{
			std::cout << "[" << byteCnt << "b.]: <<" << dataRead << ">>\n";
			std::vector<int> outVec = {};
			parseText(dataRead, outVec);
			
			for (int cVal : outVec)
			{
				dataDec.push_back(cVal);

				if (dataDec.size() > dataDecBuffer) dataDec.pop_front();
							
				renderLock.lock();
				if (dataDec.size() > 1)
				{
					renderDec.resize(dataDec.size());
					std::copy(dataDec.begin(), dataDec.end(), renderDec.begin());
				}
				renderLock.unlock();

				appendToDB(opCounter, cVal);

				opCounter++;
			}
		}
		
	}
}

int main()
{
	int portNo = 0;
	int appMode = 1;
	std::cout << "Input app mode: 1 - generator, 2 - receiver\n";
	std::cin >> appMode;
	if (appMode < 1) appMode = 1;
	if (appMode > 2) appMode = 2;

	if (appMode == 1) std::cout << "Generator mode selected\n";
	if (appMode == 2) std::cout << "Receiver mode selected\n";

    std::cout << "Input port number\n";
	std::cin >> portNo;
	std::string portTxt = "\\\\.\\COM" + std::to_string(portNo);

	comPortObj = new ceSerial(portTxt,9600,8,'N',1);

	if (comPortObj->Open() != 0)
	{
		std::cout << "Port opening error!\n";
		return 1;
	}
		

	if (appMode == 1)
	{
		std::thread appThread(runSender);
		appLoop();
		appThread.join();
	}

	if (appMode == 2)
	{
		handleMysqlInitialization("localhost",
			"root","DOOM","dataholderrelay",3306);
		opCounter = getLastDBId() + 1;

		std::cout << "Post int - op counter is " << opCounter << "\n";

		std::thread appThread(runReceiver);
		std::thread renderThread(renderChart);
		appLoop();
		appThread.join();
		renderThread.join();
	}	
		
	comPortObj->Close();
	delete(comPortObj);
	return 0;
}