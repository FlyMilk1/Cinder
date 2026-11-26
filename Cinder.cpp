#include "app/Application.h"

int main(int argc, char* argv[])
{
	Application app(Application::parseCommandLine(argc, argv));
	return app.run();
}
