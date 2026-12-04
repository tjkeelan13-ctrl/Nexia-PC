using System;
namespace Nexia.DiscordResearch
{
    public static class PageChoiceCases
    {
        public static void Run()
        {
            var input = new PageChoiceInput();
            Action<bool, bool, bool, bool, bool, double, double, long, int, bool> test =
                (a,l,r,u,d,x,y,time,expected,expectedA) =>
                {
                    input.Read(a,l,r,u,d,x,y,time,out int direction,out bool choose);
                    if (direction != expected || choose != expectedA)
                        throw new Exception("Unexpected native selection edge at " + time);
                };
            test(true,false,false,false,false,0,0,0,0,false); // Held from opening the modal.
            test(true,false,false,false,false,0,0,20,0,false);
            test(false,false,false,false,false,0.2,0,40,0,false);
            test(false,false,true,false,false,0,0,60,1,false);
            test(false,false,true,false,false,0,0,360,0,false);
            test(false,false,true,false,false,0,0,455,1,false);
            test(false,false,true,false,false,0,0,470,0,false);
            test(false,true,true,false,false,0,0,510,0,false);
            test(false,false,false,true,false,0,0,560,-1,false);
            test(false,false,false,false,false,0,-0.65,620,1,false);
            test(false,false,false,false,false,0,-0.48,640,0,false);
            test(false,false,false,false,false,-1,0,660,-1,false);
            test(true,false,false,false,false,0,0,700,0,true);
            test(true,false,false,false,false,0,0,735,0,false);
            input.Reset();
            test(true,false,false,false,false,0,0,800,0,false); // Reconnect/modal change.
            test(false,false,false,false,true,0,0,835,1,false);
            Console.WriteLine("Native D-pad, stick, hold repeat, opposite inputs, confirm and reconnect checks passed.");
        }
    }
}
