#include <assert.h>
#include "../main/setup_portal.c"

#define FORM "token=abc&preferred="
#define REST "&n2=skip&n3=skip&n4=skip&n5=skip&n6=skip&n7=skip"
#define ONE "&n1=skip" REST
#define CHECK(row) parse_form(FORM "auto&n0=" row ONE, &saved, &s)
#define HALF "0123456789abcdef0123456789abcdef"

int main(void)
{
    settings_t s, saved = {.preferred=WIFI_AUTO};
    strcpy(form_token, "abc");
    strcpy(networks[0], "keep");
    strcpy(networks[1], "A & B");
    network_count = 2;

    assert(!CHECK("keep&p0="));
    assert(!CHECK("0&p0="));
    assert(CHECK("0&p0=&o0=yes"));
    assert(!strcmp(s.profiles[0].ssid,"keep") && !s.profiles[0].password[0]);
    assert(CHECK("1&p0=A%26B+%2B+%3D%25"));
    assert(!strcmp(s.profiles[0].ssid, "A & B") && !strcmp(s.profiles[0].password, "A&B + =%"));
    assert(CHECK("manual&s0=Test-Caf%C3%A9&p0=&o0=yes"));
    assert(!strcmp(s.profiles[0].ssid, "Test-Café") && !s.profiles[0].password[0]);

    assert(!parse_form("token=wrong&preferred=auto&n0=0&p0=12345678" ONE,&saved,&s));
    assert(!parse_form("preferred=auto&n0=0&p0=12345678" ONE,&saved,&s));
    assert(!parse_form("token=abc&n0=0&p0=12345678" ONE,&saved,&s));
    assert(!parse_form(FORM "8&n0=0&p0=12345678" ONE,&saved,&s));
    assert(!CHECK("2&p0=&o0=yes"));
    assert(!CHECK("-1&p0=12345678"));
    assert(!CHECK("0&p0=short"));
    assert(!CHECK("manual&s0=&p0=12345678"));
    assert(!CHECK("manual&s0=test%00hidden&p0=12345678"));
    assert(!CHECK("manual&s0=test%a&p0=12345678"));
    assert(!CHECK("manual&s0=test%GG&p0=12345678"));
    assert(!CHECK("manual&p0=12345678&s0=%"));
    assert(CHECK("manual&s0=" HALF "&p0=" HALF HALF));
    assert(strlen(s.profiles[0].ssid)==32 && strlen(s.profiles[0].password)==64);
    assert(!CHECK("manual&s0=" HALF "0&p0=12345678"));
    assert(!CHECK("1&p0=" HALF HALF "0"));
    assert(!CHECK("1&p0=" HALF "0123456789abcdef0123456789abcdeg"));

    assert(parse_form(FORM "1&n0=0&p0=fixture01&n1=manual&s1=Test-Remote&p1=fixture02" REST,&saved,&s));
    assert(s.count==2 && s.preferred==1 && !strcmp(s.profiles[1].ssid,"Test-Remote"));
    saved = s;
    assert(parse_form(FORM "auto&n0=keep&s0=alien&p0=&n1=keep&p1=fixture03" REST,&saved,&s));
    assert(s.count==2 && s.preferred==WIFI_AUTO);
    assert(!strcmp(s.profiles[0].ssid,"keep") && !strcmp(s.profiles[0].password,"fixture01"));
    assert(!strcmp(s.profiles[1].password,"fixture03"));
    assert(parse_form(FORM "1&n0=drop&n1=keep&p1=" REST,&saved,&s));
    assert(s.count==1 && s.preferred==0 && !strcmp(s.profiles[0].ssid,"Test-Remote"));
    assert(parse_form(FORM "0&n0=drop&n1=keep&p1=" REST,&saved,&s));
    assert(s.count==1 && s.preferred==WIFI_AUTO);
    assert(!parse_form(FORM "auto&n0=drop&n1=drop" REST,&saved,&s));
    assert(!parse_form(FORM "auto&n0=keep&p0=&n1=0&p1=duplicate" REST,&saved,&s));
    assert(!parse_form(FORM "auto&n0=keep&p0=" REST,&saved,&s));
    assert(!parse_form(FORM "auto&n0=keep&p0=" ONE,&saved,&s));
    assert(!parse_form(FORM "auto&n0=manual&s0=alien&p0=&n1=keep&p1=" REST,&saved,&s));

    char escaped[193];
    html_escape(escaped, "'<>&\"");
    assert(!strcmp(escaped, "&#39;&lt;&gt;&amp;&quot;"));
    memset(escaped, 0, sizeof escaped);
    char quotes[33]; memset(quotes,'"',32); quotes[32]=0;
    html_escape(escaped, quotes);
    assert(strlen(escaped) == 192);
    puts("Portal form tests passed.");
}
