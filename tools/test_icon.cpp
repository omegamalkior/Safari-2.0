#include <windows.h>
#include <iostream>
int main(){
    auto instance=GetModuleHandleW(nullptr);
    for (int id : {101,102}) for(int size : {16,20,24,28,32,36,40,44,48,60,64,72,80,96,128,256}){
        HICON icon=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(id),IMAGE_ICON,size,size,0);
        ICONINFO info{};
        if (!icon||!GetIconInfo(icon,&info))return 2;
        BITMAP bitmap{};
        bool good=GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap)>0 &&
                  bitmap.bmWidth==size && bitmap.bmHeight==size && bitmap.bmBitsPixel==32;
        DeleteObject(info.hbmColor); DeleteObject(info.hbmMask); DestroyIcon(icon);
        if (!good)return 3;
    }
    std::cout<<"PASS 2 themes x 16 embedded Windows icon sizes\n";
}
